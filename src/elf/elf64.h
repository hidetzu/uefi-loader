/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * The parts of the 64-bit ELF layout used by the loader (elf_load.c) and its test
 * (../../test/cases.h).
 *
 * Layout and values were checked against the System V gABI (DRAFT, 10 June 2013,
 * https://www.sco.com/developers/gabi/latest/): chapter 4 Figure 4-3 (ELF Header),
 * Figure 4-4 (e_ident indexes), the tables of e_type, e_machine, EI_CLASS and
 * EI_DATA values, chapter 5 Figure 5-1 (Program Header), Figure 5-2 (p_type) and
 * Figure 5-3 (p_flags).
 * Depends on no standard C header other than stdint.h.
 */
#pragma once

#include <stdint.h>

typedef struct {
  unsigned char e_ident[16]; /* 7f 'E' 'L' 'F', 64-bit or not, endianness */
  uint16_t e_type;           /* 2 = EXEC (executable) */
  uint16_t e_machine;        /* 62 = x86-64 */
  uint32_t e_version;
  uint64_t e_entry; /* entry point address */
  uint64_t e_phoff; /* offset of the program header table (from the start of the file) */
  uint64_t e_shoff;
  uint32_t e_flags;
  uint16_t e_ehsize;
  uint16_t e_phentsize; /* size of one program header */
  uint16_t e_phnum;     /* number of program headers */
  uint16_t e_shentsize;
  uint16_t e_shnum;
  uint16_t e_shstrndx;
} Elf64_Ehdr;

typedef struct {
  uint32_t p_type; /* 1 = PT_LOAD (placed in memory) */
  uint32_t p_flags; /* PF_X, PF_W, PF_R */
  uint64_t p_offset; /* offset in the file */
  uint64_t p_vaddr;  /* virtual address to place at */
  uint64_t p_paddr;  /* physical address to place at */
  uint64_t p_filesz; /* bytes copied from the file */
  uint64_t p_memsz;  /* size in memory. The part beyond filesz (.bss) is filled with 0 */
  uint64_t p_align;
} Elf64_Phdr;

_Static_assert(sizeof(Elf64_Ehdr) == 64, "Elf64_Ehdr is 64 bytes");
_Static_assert(sizeof(Elf64_Phdr) == 56, "Elf64_Phdr is 56 bytes");

#define PT_LOAD 1
#define PT_DYNAMIC 2
#define PT_INTERP 3
#define PT_PHDR 6
#define ET_EXEC 2
#define ET_DYN 3 /* shared library or PIE */
#define PF_X 1
#define PF_W 2
#define PF_R 4
#define ELFCLASS64 2
#define EI_DATA 5     /* index of the data encoding in e_ident */
#define ELFDATA2LSB 1 /* least significant byte first (little endian) */
#define EM_X86_64 62

/*
 * Whether this is a usable ELF header (magic, 64-bit, x86-64, program headers
 * inside the file). Fitting is checked without an add that could overflow.
 * Before, it was e_phoff + table size <= size, and an e_phoff close to 2^64
 * wrapped the sum around to a small value and passed
 */
static inline int elf64_header_ok(const unsigned char *buf, uint64_t size) {
  const Elf64_Ehdr *eh = (const Elf64_Ehdr *)buf;

  return size >= sizeof(*eh) && buf[0] == 0x7f && buf[1] == 'E' &&
         buf[2] == 'L' && buf[3] == 'F' && buf[4] == ELFCLASS64 &&
         eh->e_machine == EM_X86_64 &&
         eh->e_phentsize == sizeof(Elf64_Phdr) && eh->e_phoff <= size &&
         (uint64_t)eh->e_phnum * sizeof(Elf64_Phdr) <= size - eh->e_phoff;
}
