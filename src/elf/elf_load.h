/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * elf_load: checks a kernel (ELF) and places it at its fixed addresses.
 *
 * Does not depend on UEFI. The function that allocates pages and the function
 * that prints a failure reason are passed by the caller in struct elf_load_ops.
 * The loader (../main.c) passes AllocatePages(AllocateAddress) and fail; the host
 * test (test/elf_test.c) passes a fake address range. Only a freestanding C header
 * (stdint.h) and the ELF layout (elf64.h) are used.
 *
 * Rules:
 *   - Segments go to p_paddr and the entry point is e_entry (as is; relocations
 *     and dynamic linking are not read)
 *   - Only 64-bit, little-endian, x86-64 ELF files of type ET_EXEC are accepted
 *   - Only PT_LOAD is placed: p_filesz bytes are copied, and the rest up to
 *     p_memsz is filled with 0
 *   - All checks are done before anything is allocated and copied. If a check
 *     fails, nothing is allocated
 * Which part of the ELF rules (System V gABI) each check comes from is in
 * elf_check in elf_load.c.
 */
#pragma once

#include <stdint.h>

#define ELF_PAGE_SIZE 4096

struct elf_load_ops {
  /*
   * Allocates pages pages at physical address addr (page aligned), stores an
   * address it can be written through in *where, and returns 1. Returns 0 if it
   * cannot (elf_load prints the reason with fail)
   */
  int (*alloc_pages)(void *ctx, uint64_t addr, uint64_t pages, void **where);
  /* Print one line with the failure reason. printf-style format (pass uint64_t for %#lx) */
  void (*fail)(const char *fmt, ...);
  void *ctx; /* passed to alloc_pages as is */
};

/* What was placed */
struct elf_image {
  uint64_t entry;    /* entry point address (e_entry) */
  uint64_t start;    /* start of the placed range (lowest p_paddr) */
  uint64_t end;      /* end of the placed range, exclusive (highest p_paddr + p_memsz) */
  uint64_t segments; /* number of PT_LOADs placed (those with p_memsz 0 are not counted) */
};

/*
 * Checks the ELF in buf (size bytes) and stores in img what placing it would give.
 * Allocates nothing and writes nothing. Returns 1 on success; on failure prints the
 * reason with ops->fail and returns 0
 */
int elf_check(const unsigned char *buf, uint64_t size,
              const struct elf_load_ops *ops, struct elf_image *img);

/* After elf_check, places each PT_LOAD at p_paddr. Returns 1 on success; on failure prints the reason with ops->fail and returns 0 */
int elf_load(const unsigned char *buf, uint64_t size,
             const struct elf_load_ops *ops, struct elf_image *img);
