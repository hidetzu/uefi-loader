<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 hidetzu -->

# Example kernel (minimal)

The smallest kernel that uefi-loader can load and jump to. It reads the handoff structure
passed by the loader (`struct uefi_loader_info`, in the loader's `include/uefi_loader.h`),
fills the screen, draws a few squares, and stops with `hlt`. It prints no text (it has no
font).

It is made so that you can tell, just by looking at the screen, whether it could read the
handoff structure.

## What is drawn on the screen

```
+----------------------------------------------------+
|                                                    |
|  [w] [w] [w] [w] [w] [w] [w] [w] [w] [w]     [g]   |
|  [w] [w] [w] [w]                                   |
|                                                    |
|  [o] [o]                                           |
|                                                    |
+----------------------------------------------------+
```

- Background (navy): the whole screen. If it is filled, magic, version and the screen
  fields were read
- `[w]` white squares: one per memory map entry (`mmap_size / mmap_desc_size` of them).
  They wrap when a row is full
- `[o]` orange squares: one per module (`module_count` of them), one empty row below the
  white ones
- `[g]` the square in the top right: green if `acpi_rsdp` is not 0, red if it is 0
- Squares stop at the bottom edge (even with very many of them, nothing is written
  outside the screen)

If the kernel stops with the screen unchanged, it could not draw anything (wrong magic,
unknown version, no screen, or a screen geometry it cannot use). The size and colors of
the squares are in `draw.h`.

## Flow

```
uefi-loader
  | after ExitBootServices, jumps to e_entry. rdi = address of struct uefi_loader_info
  v
_start (entry.S)
  | cli. Switches to its own stack (16 KiB in .bss). rdi is left as is
  v
kernel_main(info) (kernel.c)
  | minimal_draw(info) (draw.c) reads the structure and draws on the screen
  v
stops in a cli; hlt loop
```

## Files

- `entry.S`: the entry point `_start`. Sets up the stack and calls `kernel_main`
- `kernel.c`: `kernel_main`. Draws and stops
- `draw.c`, `draw.h`: reads the structure and draws. Uses no assembly and no library, so
  the host test (`test/draw_test.c`) can call the same code
- `kernel.ld`: the layout. Starts at 1 MiB (`0x100000`) and puts the entry point first in
  `.text`
- `uefi-loader.conf`: the loader's configuration file. One line, `kernel=\kernel.elf`
- `check-elf.sh`: checks that the built ELF is in a form the loader can load
- `Makefile`

## Building

These are used on the host (Linux). On Arch Linux, they are the `clang`, `lld`, `llvm`
and `compiler-rt` (sanitizers for the test) packages.

```sh
make          # build/kernel.elf
make check    # check the shape of the ELF (including negative controls) and run the host test
make test     # run only the host test
```

The location of the handoff header (`uefi_loader.h`) is set in one place,
`UEFI_LOADER_INCLUDE` in the `Makefile` (`../../include`, the loader's `include/`).

`make test` in the loader's directory (`../..`) also runs `make check` of this example
(`test-example`).

## Running

Put these three files on an ESP (a FAT partition) and boot it:

- `\EFI\BOOT\BOOTX64.EFI`: uefi-loader
- `\uefi-loader.conf`: the one in this directory
- `\kernel.elf`: `build/kernel.elf`

The format of `\uefi-loader.conf` is in "Configuration file" in `../../README.md`.

`make test-example-boot` in the loader's directory (`../..`) boots a folder containing
these three files in QEMU (OVMF), takes a screenshot, and checks the background color and
the number of squares (`../../test/example_boot.py`).

## How it follows SPEC.md

The rules are in the loader's specification ([../../SPEC.md](../../SPEC.md)) and, for
reading the handoff structure, in the comment at the top of `uefi_loader.h`. This table
lists only where this example follows them.

| Section of SPEC.md | Where the example follows it |
| --- | --- |
| 1.1 | `-fno-pic`, `-static` and `kernel.ld` make it `ET_EXEC`. `check-elf.sh` checks the format |
| 1.2 | `kernel.ld` places it from 1 MiB (`0x100000`) with `.rodata`, `.data` and `.bss` at `ALIGN(4096)`. `-z max-page-size=0x1000`. `check-elf.sh` also checks the stricter `p_vaddr == p_paddr` |
| 1.4 | Not applicable (`p_vaddr == p_paddr`) |
| 2 | `ENTRY(_start)` in `kernel.ld`. `_start` in `entry.S` passes `rdi` to `kernel_main` untouched and never returns |
| 3.2 | `entry.S` first moves to its own stack (`stack_top`, 16 KiB in `.bss`). `-mgeneral-regs-only` avoids SSE. It also executes `cli` to be safe |
| 4 | `minimal_draw` in `draw.c` checks magic, version and size, in that order, before reading fields |

The example does not follow section 3.2 for the framebuffer mapping: it does not build its own
page tables and writes to the framebuffer through the firmware's mapping. This works on OVMF
because the framebuffer is mapped, but it is outside what the specification promises.

`check-elf.sh`, run by `make check`, checks the shape of the built ELF (the list of checks
is at the top of `check-elf.sh`). As negative controls, `make check` also checks that an
ELF aligned to 2 MiB, a `-pie` ELF, and a wrong base address are rejected.

## Which parts of the structure are read

`minimal_draw` in `draw.c` checks `magic`, `version` and `size` in the order of the
reading rules at the top of `uefi_loader.h`, and then reads these fields:

| Field | Used for |
| --- | --- |
| `magic`, `version`, `size` | the reading rules at the top of `uefi_loader.h` |
| `fb_base`, `fb_size`, `fb_width`, `fb_height`, `fb_pitch`, `fb_format` | The screen. Nothing is drawn if `fb_base` is 0. `fb_pitch` is the number of bytes per row. Only RGBX and BGRX `fb_format`s are drawn. Nothing is drawn if `fb_pitch` is not a multiple of 4, if `fb_pitch < fb_width * 4`, or if `fb_size < fb_pitch * fb_height` |
| `mmap_size`, `mmap_desc_size` | The number of white squares. The map contents are not read |
| `acpi_rsdp` | The color of the top-right square. What it points to is not read |
| `module_count` | The number of orange squares. Only when `size` covers the fields up to `module_entry_size` |

The host test (`test/draw_test.c`) `malloc`s the handoff structure and the screen at
exactly their size and calls `minimal_draw` under AddressSanitizer and
UndefinedBehaviorSanitizer. It checks the drawn pixels and the number of squares, and, as
negative controls, that with a wrong magic, an unknown version, or a small `size` (16
bytes, just short of the screen fields, up to the screen fields, up to the map fields) it
reads nothing beyond that (ASan would stop it) and draws nothing on the screen.

## References

A Japanese tutorial on Zenn by the same author:
『OSが起動する前に、誰が自分のコードを呼ぶのか？ ―― QEMUで作る小さなUEFIローダー』
("Who calls your code before the OS boots? A small UEFI loader built with QEMU",
https://zenn.dev/hidetzu/books/uefi-loader-qemu ), and its sample code
(https://github.com/hidetzu/uefi-loader-lab , `kernel/kernel.c` and `Makefile` in its
`uefi-loader` directory at commit `3703b4f`).

- Chapter 5 "Placing the kernel", sections 5-2 (the kernel), 5-3 (link-time addresses) and
  5-4 (ELF header and program headers): building as ELF with the System V ABI and linking
  to be placed at 1 MiB; `-fno-pic -mno-red-zone -ffreestanding`;
  `-z max-page-size=0x1000`
- Chapter 6 "Starting the kernel", section 6-3 (calling the entry point; the boundary
  between calling conventions): the loader calls `e_entry` as a System V ABI function and
  passes the argument in `rdi`; the kernel does not return from its entry point and stops
  in a `hlt` loop

What differs from the kernel in the book:

- The book uses no linker script and sets the layout with
  `--image-base=0x100000 -e kmain`. Here the layout is written in `kernel.ld`, and the
  entry point is placed first in `.text` (so that its address is fixed and `make check`
  can check it)
- The book's kernel takes no argument, runs on the loader's stack, and prints one line to
  the serial port. Here it takes the handoff structure in `rdi`, switches to its own
  stack, and draws on the screen (the structure carries the screen, so you can see that
  it was read)

## License

MIT (`SPDX-License-Identifier: MIT`). Only the handoff header `uefi_loader.h` is 0BSD.
