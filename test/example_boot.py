#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 hidetzu
"""Boots the example kernel (examples/minimal) from the loader in QEMU and checks it.

  python3 test/example_boot.py --efi build/BOOTX64.EFI --kernel examples/minimal/build/kernel.elf \\
      --out build/test/example-boot [--ovmf /usr/share/edk2/x64] [--timeout 60]
      [--ovmf-code <file>] [--ovmf-vars <file>]

--ovmf is the directory with OVMF_CODE.4m.fd and OVMF_VARS.4m.fd (the names on Arch).
--ovmf-code and --ovmf-vars name the two files directly, for distributions that use other
names (Ubuntu: /usr/share/OVMF/OVMF_CODE_4M.fd and OVMF_VARS_4M.fd)

For each case, \\EFI\\BOOT\\BOOTX64.EFI, \\kernel.elf and \\uefi-loader.conf (unless the case
leaves it out) are put in an ESP folder (out/<case>/esp, shown to QEMU as a FAT disk with fat:rw:) and QEMU is booted.

  1. Wait for the "handing over" line in the loader's output (COM1). Also check here that
     the addresses on the module lines are 4 KiB aligned, and that the cmdline line
     matches the configuration file
  2. Wait a little for the example to finish drawing, then take the screen with the
     monitor's screendump (out/<case>/screen.ppm)
  3. Read the screen by the example's rules (what it draws, in examples/minimal/README.md,
     and the colors in draw.h):
       - the background color (navy) covers most of the screen: magic, version and the
         screen fields were read
       - at least one white box: the memory map fields were read
       - the number of orange boxes equals the case's module count: module_count was read
       - the top right corner is green: acpi_rsdp is nonzero (QEMU q35 has ACPI)
     Boxes are counted by dividing the number of pixels of a color by the pixels in one
     box (16 x 16)

Cases: two modules and a cmdline ("modules"), no modules ("none", a negative control
where orange is 0), and no configuration file ("noconf": the loader must say so and fall
back to \\kernel.elf).

One more case, "log" (run_log_case), makes the loader fail on purpose (kernel= names a
file that is not there) and checks the log file: the loader must add its lines to the
end of \\uefi-loader.log without touching what was there, and leave a \\log.txt of the
user's alone.

One more, "nomodule" (run_missing_module_case), names a module= file that is not there:
the loader must stop with a [FAIL] line naming it and never enter the kernel (no
"handing over" line, and the screen shows the loader's red [FAIL] text, not the
example's background).

If everything matches, prints "example-boot: all ok" and exits with 0. QEMU is stopped
however the script exits.
Host requirements: qemu-system-x86_64, OVMF (edk2-ovmf on Arch, ovmf on Ubuntu)
"""
import argparse
import collections
import os
import re
import shutil
import socket
import subprocess
import sys
import time

# Same values as the example's draw.h
BOX = 16
MARGIN = 16
BG, MMAP, MODULE, RSDP = (0x10, 0x30, 0x50), (0xf0, 0xf0, 0xf0), (0xf0, 0xa0, 0x20), (0x40, 0xc0, 0x40)
# The color of the loader's [FAIL] text (src/screen.c)
FAIL_TEXT = (0xff, 0x50, 0x50)

# (name, configuration file (None: no file), number of modules, cmdline)
CASES = [
    ("modules", "kernel=\\kernel.elf\nmodule=\\kernel.elf\nmodule=\\uefi-loader.conf\ncmdline=example  test=1\n",
     2, "example  test=1"),
    ("none", "kernel=\\kernel.elf\n", 0, ""),
    ("noconf", None, 0, ""),
]


def read_ppm(path):
    data = open(path, "rb").read()
    parts = data.split(b"\n", 3)
    if parts[0] != b"P6":
        raise ValueError("not a P6 ppm")
    w, h = map(int, parts[1].split())
    return w, h, parts[3]


def colors(px):
    """Number of pixels per color ((r, g, b))"""
    return collections.Counter(zip(px[0::3], px[1::3], px[2::3]))


def at(px, w, x, y):
    i = (y * w + x) * 3
    return tuple(px[i:i + 3])


def run_case(a, name, conf, modules, cmdline):
    base = os.path.join(a.out, name)
    esp = os.path.join(base, "esp")
    shutil.rmtree(base, ignore_errors=True)
    os.makedirs(os.path.join(esp, "EFI", "BOOT"))
    shutil.copyfile(a.efi, os.path.join(esp, "EFI", "BOOT", "BOOTX64.EFI"))
    shutil.copyfile(a.kernel, os.path.join(esp, "kernel.elf"))
    if conf is not None:
        open(os.path.join(esp, "uefi-loader.conf"), "w").write(conf)
    vars_fd = os.path.join(base, "OVMF_VARS.4m.fd")
    shutil.copyfile(a.ovmf_vars, vars_fd)
    serial = os.path.join(base, "serial.log")
    mon = os.path.join(base, "mon.sock")
    ppm = os.path.join(base, "screen.ppm")
    q = subprocess.Popen(
        ["qemu-system-x86_64", "-machine", "q35", "-m", "256M", "-display", "none",
         "-drive", f"if=pflash,format=raw,readonly=on,file={a.ovmf_code}",
         "-drive", f"if=pflash,format=raw,file={vars_fd}",
         "-drive", f"format=raw,file=fat:rw:{esp}",
         "-serial", f"file:{serial}", "-monitor", f"unix:{mon},server,nowait", "-net", "none"],
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        end = time.time() + a.timeout
        text = ""
        while time.time() < end and q.poll() is None:
            if os.path.exists(serial):
                text = open(serial, "rb").read().decode("utf-8", "replace")
                if "handing over at" in text:
                    break
            time.sleep(0.2)
        if "handing over at" not in text:
            return f"no 'handing over' line from the loader within {a.timeout} s ({serial})"
        if conf is None and "no \\uefi-loader.conf; using \\kernel.elf" not in text:
            return "no 'no \\uefi-loader.conf; using \\kernel.elf' line from the loader"
        # module addresses (4 KiB) and cmdline (the loader's lines)
        addrs = re.findall(r"\[ OK \] module (\S+) \((\d+) bytes\) at 0x([0-9a-f]+)", text)
        if len(addrs) != modules:
            return f"the loader read {len(addrs)} modules, not {modules}"
        for mname, _, addr in addrs:
            if int(addr, 16) % 4096:
                return f"module {mname} at 0x{addr} is not 4 KiB aligned"
        if f'cmdline "{cmdline}"' not in text:
            return f'no cmdline "{cmdline}" line from the loader'
        time.sleep(2)  # until the example has drawn (it draws once, in a few ms; leave some slack)
        s = socket.socket(socket.AF_UNIX)
        s.connect(mon)
        s.sendall(f"screendump {ppm}\n".encode())
        for _ in range(50):
            time.sleep(0.1)
            if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                break
        time.sleep(0.5)
        s.close()
        w, h, px = read_ppm(ppm)
        c = colors(px)
        bg = c[BG]
        white = c[MMAP] // (BOX * BOX)
        orange = c[MODULE] // (BOX * BOX)
        corner = at(px, w, w - MARGIN - BOX // 2, MARGIN + BOX // 2)
        got = f"{w}x{h}, background {bg * 100 // (w * h)}%, white {white}, orange {orange}, corner {corner}"
        if bg * 2 < w * h:
            return f"the background is not drawn ({got})"
        if white < 1:
            return f"no white boxes for the memory map ({got})"
        if orange != modules:
            return f"{orange} orange boxes, not {modules} ({got})"
        if corner != RSDP:
            return f"the corner is not green (acpi_rsdp) ({got})"
        print(f"{name:8s} ok  ({got}; modules at {', '.join('0x' + x for _, _, x in addrs) or '-'})")
        return None
    finally:
        q.kill()
        q.wait()


def screendump(mon, ppm):
    """Take the screen with the monitor's screendump. Returns (width, height, pixels)"""
    s = socket.socket(socket.AF_UNIX)
    s.connect(mon)
    s.sendall(f"screendump {ppm}\n".encode())
    for _ in range(50):
        time.sleep(0.1)
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
    time.sleep(0.5)
    s.close()
    return read_ppm(ppm)


def boot_until(a, base, esp, line, done=None, screen=False):
    """Boot QEMU on the ESP folder until line appears on COM1 (or the timeout). Returns the output.
    done: a function that returns True once what the case reads from the ESP folder is there
    (QEMU writes the FAT folder back a little after the guest writes); it is waited for up to
    10 s more before QEMU is stopped. screen: also take the screen (base/screen.ppm) before
    stopping QEMU; the output is then (text, (width, height, pixels))"""
    vars_fd = os.path.join(base, "OVMF_VARS.4m.fd")
    shutil.copyfile(a.ovmf_vars, vars_fd)
    serial = os.path.join(base, "serial.log")
    mon = os.path.join(base, "mon.sock")
    q = subprocess.Popen(
        ["qemu-system-x86_64", "-machine", "q35", "-m", "256M", "-display", "none",
         "-drive", f"if=pflash,format=raw,readonly=on,file={a.ovmf_code}",
         "-drive", f"if=pflash,format=raw,file={vars_fd}",
         "-drive", f"format=raw,file=fat:rw:{esp}",
         "-serial", f"file:{serial}", "-monitor", f"unix:{mon},server,nowait", "-net", "none"],
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        end = time.time() + a.timeout
        text = ""
        while time.time() < end and q.poll() is None:
            if os.path.exists(serial):
                text = open(serial, "rb").read().decode("utf-8", "replace")
                if line in text:
                    break
            time.sleep(0.2)
        time.sleep(1)  # let QEMU finish writing the FAT folder
        settle = time.time() + 10
        while done and not done() and time.time() < settle and q.poll() is None:
            time.sleep(0.2)
        if not screen:
            return text
        return text, screendump(mon, os.path.join(base, "screen.ppm"))
    finally:
        q.kill()
        q.wait()


def run_log_case(a):
    """The loader fails (no kernel file) and adds to \\uefi-loader.log, keeping other files"""
    base = os.path.join(a.out, "log")
    esp = os.path.join(base, "esp")
    shutil.rmtree(base, ignore_errors=True)
    os.makedirs(os.path.join(esp, "EFI", "BOOT"))
    shutil.copyfile(a.efi, os.path.join(esp, "EFI", "BOOT", "BOOTX64.EFI"))
    open(os.path.join(esp, "uefi-loader.conf"), "w").write("kernel=\\missing.elf\n")
    other = b"a file of the user's; the loader must not touch it\n"
    earlier = b"an earlier run\n"
    open(os.path.join(esp, "log.txt"), "wb").write(other)
    open(os.path.join(esp, "uefi-loader.log"), "wb").write(earlier)
    log_path = os.path.join(esp, "uefi-loader.log")
    text = boot_until(a, base, esp, "stopped.",
                      done=lambda: os.path.exists(log_path) and
                      b"missing.elf: not found" in open(log_path, "rb").read())
    if "\\missing.elf: not found" not in text:
        return f"no '[FAIL] \\missing.elf: not found' line ({base}/serial.log)"
    if "wrote \\uefi-loader.log" not in text:
        return "the loader did not say it wrote \\uefi-loader.log"
    if open(os.path.join(esp, "log.txt"), "rb").read() != other:
        return "\\log.txt was changed or deleted"
    log = open(os.path.join(esp, "uefi-loader.log"), "rb").read()
    if not log.startswith(earlier):
        return "the old contents of \\uefi-loader.log were not kept at its start"
    if b"\\missing.elf: not found" not in log[len(earlier):]:
        return "the [FAIL] line was not added to \\uefi-loader.log"
    names = sorted(os.listdir(esp))
    if names != ["EFI", "log.txt", "uefi-loader.conf", "uefi-loader.log"]:
        return f"the ESP root has {names}"
    print(f"{'log':8s} ok  (\\uefi-loader.log {len(earlier)} -> {len(log)} bytes, \\log.txt kept)")
    return None


def run_missing_module_case(a):
    """A module= file is not there: [FAIL] naming it, and the kernel is never entered"""
    base = os.path.join(a.out, "nomodule")
    esp = os.path.join(base, "esp")
    shutil.rmtree(base, ignore_errors=True)
    os.makedirs(os.path.join(esp, "EFI", "BOOT"))
    shutil.copyfile(a.efi, os.path.join(esp, "EFI", "BOOT", "BOOTX64.EFI"))
    shutil.copyfile(a.kernel, os.path.join(esp, "kernel.elf"))
    open(os.path.join(esp, "uefi-loader.conf"), "w").write(
        "kernel=\\kernel.elf\nmodule=\\missing.bin\n")
    # Wait for "stopped." (after [FAIL]) or "handing over" (the failure this case looks for)
    text, (w, h, px) = boot_until(a, base, esp, "stopped.", screen=True)
    fails = [l.strip() for l in text.splitlines() if "[FAIL]" in l]
    if "handing over at" in text:
        return "the loader handed over to the kernel instead of stopping"
    if not any("\\missing.bin" in l for l in fails):
        return f"no [FAIL] line naming \\missing.bin ({base}/serial.log)"
    n = colors(px)
    got = f"{w}x{h}, example background {n[BG] * 100 // (w * h)}%, [FAIL] text pixels {n[FAIL_TEXT]}"
    if n[BG] * 2 >= w * h:
        return f"the screen shows the example's drawing ({got})"
    if n[FAIL_TEXT] == 0:
        return f"no red [FAIL] text on the screen ({got})"
    print(f"{'nomodule':8s} ok  (stopped: {fails[0]}; {got})")
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--efi", required=True)
    ap.add_argument("--kernel", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--ovmf", default="/usr/share/edk2/x64")
    ap.add_argument("--ovmf-code")
    ap.add_argument("--ovmf-vars")
    ap.add_argument("--timeout", type=float, default=60)
    a = ap.parse_args()
    a.ovmf_code = a.ovmf_code or os.path.join(a.ovmf, "OVMF_CODE.4m.fd")
    a.ovmf_vars = a.ovmf_vars or os.path.join(a.ovmf, "OVMF_VARS.4m.fd")
    bad = []
    for name, conf, modules, cmdline in CASES:
        why = run_case(a, name, conf, modules, cmdline)
        if why:
            print(f"{name:8s} FAILED  ({why})")
            bad.append(name)
    for name, run in (("log", run_log_case), ("nomodule", run_missing_module_case)):
        why = run(a)
        if why:
            print(f"{name:8s} FAILED  ({why})")
            bad.append(name)
    print("example-boot: all ok" if not bad else "example-boot: FAILED: " + " ".join(bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
