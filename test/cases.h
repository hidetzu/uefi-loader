/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Test ELF files (run on the host by elf_test.c). One valid ELF is built, then
 * broken in one place at a time.
 *
 * Layout of the valid ELF (addresses are the test's "physical" addresses, from T_BASE):
 *
 *   file                              placed at
 *   0x0000  Elf64_Ehdr
 *   0x0040  Elf64_Phdr x 3
 *           [0] PT_LOAD A  ---------> T_BASE + 0x0000  filesz 0x100, memsz 0x100
 *           [1] PT_LOAD B  ---------> T_BASE + 0x2000  filesz 0x100, memsz 0x1800 (for .bss)
 *           [2] PT_NOTE (not placed)
 *   0x1000  contents of A (counting up by 1 from 0xa0)
 *   0x1100  contents of B (from 0xb0). Ends exactly at the end of the file (0x1200)
 *
 *   The entry point is T_BASE + 0x10 (inside A)
 */
#pragma once

#include <stdint.h>
#include <string.h>

#include "elf64.h"

#define T_BASE 0x200000ULL
#define T_FILE 0x1200

struct t_elf {
  unsigned char b[T_FILE];
  uint64_t size; /* size passed to the checks */
};

static Elf64_Ehdr *t_eh(struct t_elf *e) { return (Elf64_Ehdr *)e->b; }
static Elf64_Phdr *t_ph(struct t_elf *e, int i) {
  return (Elf64_Phdr *)(e->b + sizeof(Elf64_Ehdr)) + i;
}

static void t_good(struct t_elf *e) {
  memset(e, 0, sizeof(*e));
  e->size = T_FILE;
  Elf64_Ehdr *eh = t_eh(e);
  memcpy(eh->e_ident, "\177ELF", 4);
  eh->e_ident[4] = ELFCLASS64;
  eh->e_ident[EI_DATA] = ELFDATA2LSB;
  eh->e_ident[6] = 1; /* EV_CURRENT */
  eh->e_type = ET_EXEC;
  eh->e_machine = EM_X86_64;
  eh->e_version = 1;
  eh->e_entry = T_BASE + 0x10;
  eh->e_phoff = sizeof(Elf64_Ehdr);
  eh->e_ehsize = sizeof(Elf64_Ehdr);
  eh->e_phentsize = sizeof(Elf64_Phdr);
  eh->e_phnum = 3;

  Elf64_Phdr *a = t_ph(e, 0), *b = t_ph(e, 1), *n = t_ph(e, 2);
  *a = (Elf64_Phdr){.p_type = PT_LOAD, .p_flags = PF_R | PF_X,
                    .p_offset = 0x1000, .p_vaddr = T_BASE, .p_paddr = T_BASE,
                    .p_filesz = 0x100, .p_memsz = 0x100, .p_align = 0x1000};
  *b = (Elf64_Phdr){.p_type = PT_LOAD, .p_flags = PF_R | PF_W,
                    .p_offset = 0x1100, .p_vaddr = T_BASE + 0x2000,
                    .p_paddr = T_BASE + 0x2000, .p_filesz = 0x100,
                    .p_memsz = 0x1800, .p_align = 0x1000};
  *n = (Elf64_Phdr){.p_type = 4 /* PT_NOTE */, .p_offset = 0x1000,
                    .p_filesz = 0x10, .p_align = 4};
  for (int i = 0; i < 0x100; i++) {
    e->b[0x1000 + i] = (unsigned char)(0xa0 + i);
    e->b[0x1100 + i] = (unsigned char)(0xb0 + i);
  }
}

/* Ways to break it. Each changes exactly one thing after t_good */
static void t_none(struct t_elf *e) { (void)e; }
/* e_phoff + table size passes 2^64 and wraps around to a small value */
static void t_phoff_wrap(struct t_elf *e) { t_eh(e)->e_phoff = -(uint64_t)64; }
/* p_offset + p_filesz wraps around (B's contents point before the start of the file) */
static void t_offset_wrap(struct t_elf *e) { t_ph(e, 1)->p_offset = -(uint64_t)0x80; }
/* p_paddr + p_memsz wraps around */
static void t_paddr_wrap(struct t_elf *e) {
  t_ph(e, 1)->p_paddr = -(uint64_t)0x1000;
  t_ph(e, 1)->p_memsz = 0x2000;
}
static void t_et_dyn(struct t_elf *e) { t_eh(e)->e_type = ET_DYN; }
static void t_phentsize(struct t_elf *e) { t_eh(e)->e_phentsize = 64; }
/* B overlaps A */
static void t_overlap(struct t_elf *e) { t_ph(e, 1)->p_paddr = T_BASE + 0x80; }
/* B's bytes do not overlap A's, but B starts in A's page (both would allocate page T_BASE) */
static void t_shared_page(struct t_elf *e) { t_ph(e, 1)->p_paddr = T_BASE + 0x800; }
/* The program header table starts 4 bytes after the header: not a multiple of 8 */
static void t_phoff_align(struct t_elf *e) { t_eh(e)->e_phoff = sizeof(Elf64_Ehdr) + 4; }
/* The entry point is in no PT_LOAD (in the gap between A and B) */
static void t_entry_out(struct t_elf *e) { t_eh(e)->e_entry = T_BASE + 0x1000; }
static void t_no_load(struct t_elf *e) {
  t_ph(e, 0)->p_type = 4;
  t_ph(e, 1)->p_type = 4;
}
static void t_filesz_big(struct t_elf *e) { t_ph(e, 0)->p_memsz = 0x80; }
static void t_msb(struct t_elf *e) { t_eh(e)->e_ident[EI_DATA] = 2; /* ELFDATA2MSB */ }
static void t_short(struct t_elf *e) { e->size = 32; }
/* One byte past the end of the file (boundary check; B runs exactly to the end) */
static void t_past_end(struct t_elf *e) { e->size = T_FILE - 1; }

struct t_case {
  const char *name;
  void (*make)(struct t_elf *);
  const char *want; /* string expected in the refusal reason. NULL means loading must succeed */
};

static const struct t_case t_cases[] = {
    {"good", t_none, NULL},
    {"phoff-wrap", t_phoff_wrap, "bad program headers"},
    {"offset-wrap", t_offset_wrap, "outside the file"},
    {"paddr-wrap", t_paddr_wrap, "wraps around"},
    {"et-dyn", t_et_dyn, "not ET_EXEC"},
    {"phentsize", t_phentsize, "bad program headers"},
    {"overlap", t_overlap, "shares a 4 KiB page"},
    {"shared-page", t_shared_page, "shares a 4 KiB page"},
    {"phoff-align", t_phoff_align, "e_phoff 0x44 is not a multiple of 8"},
    {"entry-out", t_entry_out, "outside the loaded segments"},
    {"no-load", t_no_load, "no PT_LOAD"},
    {"filesz-big", t_filesz_big, "p_filesz"},
    {"msb", t_msb, "not a 64-bit little-endian x86-64 ELF"},
    {"short", t_short, "not an ELF file"},
    {"past-end", t_past_end, "outside the file"},
};
#define T_NCASES (sizeof(t_cases) / sizeof(t_cases[0]))
