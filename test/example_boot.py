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

For each case, \\EFI\\BOOT\\BOOTX64.EFI, \\kernel.elf and \\uefi-loader.conf are put in an ESP
folder (out/<case>/esp, shown to QEMU as a FAT disk with fat:rw:) and QEMU is booted.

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

Cases: two modules and a cmdline ("modules"), and no modules ("none", a negative
control where orange is 0). If everything matches, prints "example-boot: all ok" and
exits with 0. QEMU is stopped however the script exits.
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

# (name, configuration file, number of modules, cmdline)
CASES = [
    ("modules", "kernel=\\kernel.elf\nmodule=\\kernel.elf\nmodule=\\uefi-loader.conf\ncmdline=example  test=1\n",
     2, "example  test=1"),
    ("none", "kernel=\\kernel.elf\n", 0, ""),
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
    print("example-boot: all ok" if not bad else "example-boot: FAILED: " + " ".join(bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
