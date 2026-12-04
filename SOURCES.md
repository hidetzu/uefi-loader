<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 hidetzu -->

# Sources

What was read or compared while writing uefi-loader. No text or code was copied from
these sources unless stated otherwise. Where a definition follows a specification,
the comment next to it names the section or table.

## Specifications

- **UEFI Specification 2.11** (UEFI Forum, November 2024).
  Read as a reference. Only names, field order, values and section/table numbers are
  written in this repository; no text of the specification is reproduced. For details,
  see the section named in each comment. Sections used:
  - 2.3.1 (Table 2.3, data types), 2.3.4 (x64 calling convention and CPU state during
    boot services)
  - 3.1.2 (watchdog timer at boot)
  - 4.2.1, 4.3.1, 4.4.1, 4.5.1, 4.6.1 (table header, system table, boot services,
    runtime services, configuration table)
  - 5.3.3, Table 5.6 (GPT partition entry)
  - 7.2.1, 7.2.3, 7.2.4, Table 7.10, 7.3.7, 7.3.16, 7.4.6, 7.5.1, 7.5.2
    (memory allocation, memory map, protocol lookup, `ExitBootServices`, watchdog,
    `Stall`)
  - 8.3.1, 8.4.1, 8.5.1.1 (time, `SetVirtualAddressMap`, reset)
  - 9.1.1 (Loaded Image Protocol)
  - 10.2, 10.3.1, 10.3.5.1 (Device Path, Hard Drive media device path)
  - 12.4.1 (Simple Text Output Protocol), 12.9.2 (Graphics Output Protocol)
  - 13.4, 13.5 (Simple File System Protocol, File Protocol)
- **System V Application Binary Interface, AMD64 Architecture Processor Supplement**
  (x86-64 psABI): the function calling sequence (argument registers, stack alignment
  at entry, direction flag). Used for the kernel entry convention in `SPEC.md`. The
  version and section numbers were not checked (from memory).
- **System V ABI, generic part (gABI)**, DRAFT of 10 June 2013
  (<https://www.sco.com/developers/gabi/latest/>): chapter 4 (ELF header) and
  chapter 5 (program header). Used for `src/elf/`.

## Compared, not copied

- **EDK II** `MdePkg/Include` (tianocore/edk2, commit
  `aec2441aff9ab3f35ebe09d85847df46a523d21f` and tag `edk2-stable202505`;
  BSD-2-Clause-Patent). The field order of the UEFI structures in `src/efi.h` was
  checked against these headers. The definitions themselves follow the specification.
- **Limine boot protocol** (`PROTOCOL.md`, trunk `877c2d4`) and **Multiboot2
  Specification** version 2.0. Compared while designing the handoff structure in
  `include/uefi_loader.h` (single fixed structure, how the memory map and modules are
  passed). Neither text nor code was copied.

## Data

- **Shinonome font** 0.9.11p1, `bdf/shnm8x16a.bdf` (ASCII 0x20–0x7E), public domain.
  `font/font8x16.h` is generated from it by `tools/bdf2font.py`. Source:
  `http://openlab.ring.gr.jp/efont/dist/shinonome/shinonome-0.9.11p1.tar.bz2`
  (sha256 `95663c95c92ba5765f63ccbdf033eb93b707be01812a989c548db943479c838f`, the value
  of the copy downloaded on 2026-12-02; there is no official checksum).
  See the "Font" section of `docs/internals.md`.

## Related writing by the author

- A Japanese tutorial on Zenn, 『OSが起動する前に、誰が自分のコードを呼ぶのか？ ――
  QEMUで作る小さなUEFIローダー』 ("Who calls your code before the OS boots? A small
  UEFI loader built with QEMU", <https://zenn.dev/hidetzu/books/uefi-loader-qemu>),
  and its sample code (<https://github.com/hidetzu/uefi-loader-lab>, commit
  `3703b4f`). The example kernel in `examples/minimal` follows chapters 5 and 6 of
  that book (see `examples/minimal/README.md`).
