/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * How the example kernel is laid out.
 *
 * The loader places each PT_LOAD at its p_paddr as is and jumps to e_entry. It does
 * not read relocation tables, so the kernel is an ET_EXEC that runs at a fixed address.
 *
 * The kernel starts at 1 MiB (0x100000). Memory below 1 MiB may be in use by legacy PC
 * conventions (the BIOS area, the VGA window and so on), so it is avoided. The loader
 * stops if it cannot get the memory at that address from the firmware.
 *
 * The entry point (_start, in entry.S) goes into .text.entry so that it comes first in
 * .text. That makes e_entry 0x100000 (checked by make check).
 * The segments (.text, .rodata, .data, .bss) are aligned to 4 KiB, because the loader
 * allocates memory in pages.
 */
ENTRY(_start)

SECTIONS {
  . = 0x100000;

  .text : {
    KEEP(*(.text.entry))
    *(.text .text.*)
  }

  .rodata : ALIGN(4096) {
    *(.rodata .rodata.*)
  }

  .data : ALIGN(4096) {
    *(.data .data.*)
  }

  .bss : ALIGN(4096) {
    *(.bss .bss.*)
    *(COMMON)
  }

  /DISCARD/ : {
    *(.comment)
    *(.note .note.*)
    *(.eh_frame)
  }
}
