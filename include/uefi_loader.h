/* SPDX-License-Identifier: 0BSD */
/*
 * Copyright (c) 2026 hidetzu
 *
 * Permission to use, copy, modify, and/or distribute this software for
 * any purpose with or without fee is hereby granted.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL
 * WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE
 * FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY
 * DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN
 * AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT
 * OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * This header is 0BSD so that a kernel can copy it without any attribution
 * requirement. The rest of uefi-loader is MIT (../LICENSE), except the font
 * data, which is public domain (../LICENSES/LicenseRef-PublicDomain.txt).
 */
/*
 * The handoff contract between the UEFI loader and the kernel.
 * The rules of the contract are written in this one comment only. The
 * specification document (../SPEC.md) points here.
 *
 * Rules:
 * - Handoff: the loader jumps to the kernel entry point using the System V ABI,
 *   with the physical address of this structure in rdi. Nothing is passed in
 *   any other register. IF=0 at the entry point.
 * - If magic does not match, the kernel reads nothing. If version is unknown,
 *   the kernel reads nothing beyond the first 16 bytes (magic, version, size).
 * - The structure is extended only by adding fields at the end. Existing fields
 *   never move.
 * - size is the number of bytes the loader wrote. The kernel reads a field X
 *   only when offsetof(X) + sizeof(X) <= size.
 * - version is raised only when the layout or meaning changes (not when fields
 *   are added at the end).
 * - All addresses are 64-bit physical addresses.
 * - Strings are NUL-terminated. cmdline is never 0 (when empty, it points to "").
 * - A module's name is the string exactly as written in the configuration file.
 * - The memory map is the result of UEFI GetMemoryMap as is (not sorted, not
 *   merged). Step to the next entry by mmap_desc_size.
 * - Everything handed over (this structure, the module list and contents, the
 *   strings) is placed in EfiLoaderData. The kernel must not hand out LoaderData
 *   regions until it has finished reading them.
 * - If fb_base is 0, there is no screen. fb_format is one of UEFI_LOADER_FB_*.
 * - The loader does not call SetVirtualAddressMap. The kernel calls Runtime
 *   Services (found through efi_system_table) with the identity mapping as is.
 * - boot_part_guid is the 16 bytes of the Unique Partition GUID of the GPT
 *   partition entry (from byte 16 of the entry), as is (the in-memory layout of
 *   EFI_GUID; to print it as a string, read the first 4, 2 and 2 bytes reversed).
 *   The kernel can compare it byte by byte with the partition entries.
 *   If it cannot be obtained (an MBR disk, for example), all 16 bytes are 0.
 *
 * To get the same layout for the loader (MS ABI) and the kernel (System V ABI),
 * only stdint.h types are used, 8-byte fields are placed at multiples of 8, and
 * padding is written out by hand as fields (reserved*). The layout is checked by
 * the _Static_assert lines below.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* Reads "UEFI-LDR" in memory (little endian) */
#define UEFI_LOADER_MAGIC 0x52444c2d49464555ULL
#define UEFI_LOADER_VERSION 1

/* fb_format. Same numbers as UEFI EFI_GRAPHICS_PIXEL_FORMAT */
#define UEFI_LOADER_FB_RGBX 0 /* byte 0 is red */
#define UEFI_LOADER_FB_BGRX 1 /* byte 0 is blue */

/* One file read by the loader. The list has one entry every module_entry_size bytes */
struct uefi_loader_module {
  uint64_t base; /* address of the contents */
  uint64_t size; /* size of the contents in bytes */
  uint64_t name; /* address of the name (NUL-terminated string) */
};

struct uefi_loader_info {
  uint64_t magic;   /* UEFI_LOADER_MAGIC */
  uint32_t version; /* UEFI_LOADER_VERSION */
  uint32_t size;    /* number of bytes the loader wrote */

  /* Screen (GOP) */
  uint64_t fb_base;   /* 0 if there is no screen */
  uint64_t fb_size;   /* in bytes */
  uint32_t fb_width;  /* in pixels */
  uint32_t fb_height; /* in pixels */
  uint32_t fb_pitch;  /* bytes per row */
  uint32_t fb_format; /* UEFI_LOADER_FB_* */

  /* Memory map (an array of UEFI EFI_MEMORY_DESCRIPTOR) */
  uint64_t mmap_base;
  uint64_t mmap_size;         /* size of the whole map in bytes */
  uint64_t mmap_desc_size;    /* size of one entry in bytes */
  uint32_t mmap_desc_version; /* UEFI DescriptorVersion */
  uint32_t reserved0;         /* padding. 0 */

  /* Firmware tables */
  uint64_t acpi_rsdp;        /* ACPI RSDP. 0 if none */
  uint64_t efi_system_table; /* EFI_SYSTEM_TABLE */

  /* Files read and the string for the kernel */
  uint64_t modules;           /* address of the array of struct uefi_loader_module */
  uint32_t module_count;      /* number of entries */
  uint32_t module_entry_size; /* size of one entry in bytes */
  uint64_t cmdline;           /* address of a NUL-terminated string */

  /* GPT Unique Partition GUID of the boot partition (layout: see the comment at the top) */
  uint8_t boot_part_guid[16];
};

#define UEFI_LOADER_CHECK(type, field, off, sz)                       \
  _Static_assert(offsetof(struct type, field) == (off), #field " offset"); \
  _Static_assert(sizeof(((struct type *)0)->field) == (sz), #field " size")

UEFI_LOADER_CHECK(uefi_loader_module, base, 0, 8);
UEFI_LOADER_CHECK(uefi_loader_module, size, 8, 8);
UEFI_LOADER_CHECK(uefi_loader_module, name, 16, 8);
_Static_assert(sizeof(struct uefi_loader_module) == 24, "uefi_loader_module size");

UEFI_LOADER_CHECK(uefi_loader_info, magic, 0, 8);
UEFI_LOADER_CHECK(uefi_loader_info, version, 8, 4);
UEFI_LOADER_CHECK(uefi_loader_info, size, 12, 4);
UEFI_LOADER_CHECK(uefi_loader_info, fb_base, 16, 8);
UEFI_LOADER_CHECK(uefi_loader_info, fb_size, 24, 8);
UEFI_LOADER_CHECK(uefi_loader_info, fb_width, 32, 4);
UEFI_LOADER_CHECK(uefi_loader_info, fb_height, 36, 4);
UEFI_LOADER_CHECK(uefi_loader_info, fb_pitch, 40, 4);
UEFI_LOADER_CHECK(uefi_loader_info, fb_format, 44, 4);
UEFI_LOADER_CHECK(uefi_loader_info, mmap_base, 48, 8);
UEFI_LOADER_CHECK(uefi_loader_info, mmap_size, 56, 8);
UEFI_LOADER_CHECK(uefi_loader_info, mmap_desc_size, 64, 8);
UEFI_LOADER_CHECK(uefi_loader_info, mmap_desc_version, 72, 4);
UEFI_LOADER_CHECK(uefi_loader_info, reserved0, 76, 4);
UEFI_LOADER_CHECK(uefi_loader_info, acpi_rsdp, 80, 8);
UEFI_LOADER_CHECK(uefi_loader_info, efi_system_table, 88, 8);
UEFI_LOADER_CHECK(uefi_loader_info, modules, 96, 8);
UEFI_LOADER_CHECK(uefi_loader_info, module_count, 104, 4);
UEFI_LOADER_CHECK(uefi_loader_info, module_entry_size, 108, 4);
UEFI_LOADER_CHECK(uefi_loader_info, cmdline, 112, 8);
UEFI_LOADER_CHECK(uefi_loader_info, boot_part_guid, 120, 16);
_Static_assert(sizeof(struct uefi_loader_info) == 136, "uefi_loader_info size");
_Static_assert(_Alignof(struct uefi_loader_info) == 8, "uefi_loader_info alignment");

#undef UEFI_LOADER_CHECK
