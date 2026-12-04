<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 hidetzu -->

# uefi-loader

[![ci](https://github.com/hidetzu/uefi-loader/actions/workflows/ci.yml/badge.svg)](https://github.com/hidetzu/uefi-loader/actions/workflows/ci.yml)

A small UEFI boot loader for x86-64 that boots your own ELF kernel. It reads the kernel from the
ESP (the FAT partition it was started from), places it in memory, leaves boot services, and jumps
to it with one structure that describes the machine.

| Question | Answer |
| --- | --- |
| Who places the kernel in memory | uefi-loader, at the `p_paddr` of each `PT_LOAD` |
| Who calls `ExitBootServices` | uefi-loader, just before the jump |
| What the kernel receives | `rdi` = the physical address of `struct uefi_loader_info` (screen, memory map, ACPI, system table, modules, cmdline) |

It boots ELF kernels only (no Linux EFI stub, no PIE kernels). It is built with clang and lld;
no EDK II, gnu-efi or libc is needed. A Japanese tutorial on writing a loader like this, by the
same author: <https://zenn.dev/hidetzu/books/uefi-loader-qemu>

## Try it on QEMU

On an Arch Linux host, in this directory:

```sh
sudo pacman -S --needed clang lld compiler-rt qemu-system-x86 edk2-ovmf python
make
make run-example
```

On other distributions the packages have similar names (clang, lld, qemu-system-x86, OVMF).
`OVMF=<dir>` tells make where `OVMF_CODE.4m.fd` and `OVMF_VARS.4m.fd` are
(default `/usr/share/edk2/x64`).

`make run-example` builds the example kernel (`examples/minimal/`), puts it in a folder that QEMU
shows as a FAT disk, and boots it. It worked if the terminal ends with:

```
[ OK ] read \kernel.elf (8992 bytes)
[ OK ] load 0x100000-0x105000 (2 segments), entry 0x100000
[ OK ] cmdline ""
handing over at 0xe51f000 (0 modules)
```

and the QEMU window turns navy with rows of white squares (one per memory map entry) and a green
square in the top right corner (an ACPI table was handed over). The example has no font, so it
prints nothing. It stops there; quit with Ctrl+C. Sizes and addresses may differ.

With modules in the configuration file, an orange square appears for each one.

The loader writes the same lines on the screen too, and after leaving the firmware, two more.
This is the loader's screen just before the example starts (two modules in the configuration
file; the example then draws over it):

![The loader's screen on QEMU: it reads the configuration file, the kernel and two modules, loads the kernel at 0x100000, exits boot services and jumps to the kernel](docs/loader.png)

The line `boot partition: partition 1 is not on a GPT disk` is not an error: the folder QEMU
shows with `fat:rw:` is not a GPT disk (see "What `efi_main` does" in
[docs/internals.md](docs/internals.md)).

What the example kernel draws after the jump (two modules, so two orange squares):

![The example kernel's screen on QEMU: a navy background, a row of white squares for the memory map entries, two orange squares for the modules and a green square in the top right corner](docs/example.png)

Tests: `make test` runs the host tests (no QEMU). `make test-example-boot` boots the example on
QEMU and checks the screen automatically.

## Run on a real machine

Before you start:

- The loader is not signed and does not support Secure Boot. Turn Secure Boot off in the
  firmware settings (on a Mac with a T2 chip, in Startup Security Utility, which also has to
  allow booting from external media for a USB stick)
- The loader uses the GOP mode the firmware has already set (it does not change modes). That mode
  must have a framebuffer the loader can write to directly, in RGB or BGR order
  (`PixelRedGreenBlueReserved8BitPerColor` or `PixelBlueGreenRedReserved8BitPerColor`).
  Otherwise the loader stops at once, before it reads or writes any file
- The loader does not verify what it loads: it runs whatever kernel and modules the configuration
  file names. Use only an ESP, a kernel and modules you trust

Put `build/BOOTX64.EFI` at `\EFI\BOOT\BOOTX64.EFI` on a FAT32 EFI System partition (for example on
a USB stick), with your kernel and configuration file at the root, and choose the disk in the
firmware's boot menu. If the loader stops with `[FAIL]`, read `\uefi-loader.log` on that partition
(see "`\uefi-loader.log`" in [docs/internals.md](docs/internals.md)). The loader adds to the end of
that file and never deletes or writes any other file. The log, like the screen, shows the boot
partition's GUID and the cmdline; remove secret values before you share it.

## Configuration file

`\uefi-loader.conf` at the root of the ESP names what to load. Without it, the loader loads
`\kernel.elf`.

```
# comment
kernel=\kernel.elf
module=\disk.img
cmdline=console=fb
```

The rules (keys, whitespace, line endings, limits, what is an error) are at the top of
[src/config/config.h](src/config/config.h); what the kernel gets from the file is in section 6 of
[SPEC.md](SPEC.md). After `make test-config`, you can check your own file
with `build/test/loader-config-test <file>`.

## Writing a kernel for it

What a kernel must do and what the loader promises (ELF format, entry state, memory) are in
[SPEC.md](SPEC.md). The handoff structure is [include/uefi_loader.h](include/uefi_loader.h).
[examples/minimal/](examples/minimal/README.md) is the smallest kernel that follows them.

## Reading the code

Follow `efi_main` in `src/main.c` from top to bottom: `find_screen`, `console_attach_screen`,
`read_config`, `read_file`, `elf_load`, `make_handoff`, `load_modules`, `exit_and_jump`, and
`stop` on failure. What each step does is in "What `efi_main` does" in
[docs/internals.md](docs/internals.md), with diagrams of the flow and of memory, the file list,
the screen and font, and notes from QEMU and a real machine.

## What has been checked

- QEMU 11.1.3 (`-machine q35`) with OVMF from Arch's edk2-ovmf 202608: the example kernel with
  `make run-example` and `make test-example-boot` (with and without modules), on 2026-12-04
- An Intel Mac with a T2 chip (Secure Boot off): the loader read `\uefi-loader.conf`, placed the
  author's own kernel and a disk image module, and handed over to it; the kernel read the handoff
  structure, on 2026-12-04
- Not checked: the example kernel in this repository on any real machine (it was booted on QEMU
  only), Secure Boot (not supported), other real machines, and a handoff block or modules placed
  above 4 GiB

## Issues

Issues are welcome: bug reports, and also reports of the machines and firmware you tried the
loader on, whether it worked or not.

## License

MIT (see [LICENSE](LICENSE)), except [include/uefi_loader.h](include/uefi_loader.h), which is
0BSD so that a kernel can copy it without conditions. The screen font (`font/font8x16.h`) is
from the Shinonome font, which is public domain
([LICENSES/LicenseRef-PublicDomain.txt](LICENSES/LicenseRef-PublicDomain.txt)). What was read, compared or used is listed in
[SOURCES.md](SOURCES.md).

Not included: OVMF (install it from your distribution), and any kernel other than the example.
