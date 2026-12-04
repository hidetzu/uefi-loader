/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Checks a kernel (ELF) and places it at its fixed addresses. Usage is in elf_load.h.
 *
 * The ELF rules are those of the System V gABI (DRAFT, 10 June 2013,
 * https://www.sco.com/developers/gabi/latest/contents.html), chapter 4 "ELF Header"
 * and chapter 5 "Program Header". "gABI" in the comments below means these two
 * chapters of this version.
 *
 * Any value read from the file may be corrupt. Sums are checked in a form that
 * cannot overflow (subtract and compare with what remains). Before, the code
 * added first, e_phoff + table size > size and p_offset + p_filesz > size, and large
 * values wrapped around and passed.
 */
#include "elf_load.h"

#include "elf64.h"

static const Elf64_Phdr *phdr(const unsigned char *buf, const Elf64_Ehdr *eh,
                              uint64_t i) {
  return (const Elf64_Phdr *)(buf + eh->e_phoff) + i;
}

/* Whether [a, a + n) and [b, b + m) overlap. Call only after checking neither overflows */
static int overlaps(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
  return n != 0 && m != 0 && a < b + m && b < a + n;
}

/* Checks one PT_LOAD. Returns 1 on success */
static int check_segment(const Elf64_Phdr *ph, uint64_t size,
                         const struct elf_load_ops *ops) {
  /* gABI PT_LOAD: the file size must not exceed the memory size */
  if (ph->p_filesz > ph->p_memsz) {
    ops->fail("PT_LOAD at %#lx: p_filesz %#lx is larger than p_memsz %#lx",
              ph->p_paddr, ph->p_filesz, ph->p_memsz);
    return 0;
  }
  /* The contents are inside the file (p_offset + p_filesz <= size, without overflow) */
  if (ph->p_offset > size || ph->p_filesz > size - ph->p_offset) {
    ops->fail("PT_LOAD at %#lx: file bytes %#lx+%#lx are outside the file (%#lx bytes)",
              ph->p_paddr, ph->p_offset, ph->p_filesz, size);
    return 0;
  }
  /* The range to place does not go past 2^64 (p_paddr + p_memsz does not overflow) */
  if (ph->p_memsz > UINT64_MAX - ph->p_paddr) {
    ops->fail("PT_LOAD at %#lx: p_memsz %#lx wraps around the address space",
              ph->p_paddr, ph->p_memsz);
    return 0;
  }
  return 1;
}

int elf_check(const unsigned char *buf, uint64_t size,
              const struct elf_load_ops *ops, struct elf_image *img) {
  const Elf64_Ehdr *eh = (const Elf64_Ehdr *)buf;

  if (size < sizeof(*eh) || buf[0] != 0x7f || buf[1] != 'E' || buf[2] != 'L' ||
      buf[3] != 'F') {
    ops->fail("not an ELF file");
    return 0;
  }
  /*
   * gABI ELF Identification (Figure 4-4): e_ident[EI_CLASS] and e_ident[EI_DATA].
   * Only 64-bit, least significant byte first (the x86-64 byte order)
   */
  if (buf[4] != ELFCLASS64 || buf[EI_DATA] != ELFDATA2LSB ||
      eh->e_machine != EM_X86_64) {
    ops->fail("not a 64-bit little-endian x86-64 ELF");
    return 0;
  }
  /*
   * The remaining header checks are elf64_header_ok in elf64.h (the magic, 64-bit
   * and x86-64 seen above, e_phentsize equal to the size of Elf64_Phdr, and the
   * program header table (e_phentsize x e_phnum from e_phoff; gABI e_phnum) fitting
   * in the file, checked without overflow)
   */
  if (!elf64_header_ok(buf, size)) {
    ops->fail("bad program headers (e_phoff %#lx, e_phentsize %u, e_phnum %u)",
              eh->e_phoff, (unsigned)eh->e_phentsize, (unsigned)eh->e_phnum);
    return 0;
  }
  /*
   * gABI e_type. Only executables placed at fixed addresses (ET_EXEC). ET_DYN
   * (shared libraries and PIE) is rejected, since it needs its relocations applied
   */
  if (eh->e_type != ET_EXEC) {
    ops->fail("e_type %u is not ET_EXEC", (unsigned)eh->e_type);
    return 0;
  }

  img->start = UINT64_MAX;
  img->end = 0;
  img->segments = 0;
  int entry_ok = 0;
  for (uint64_t i = 0; i < eh->e_phnum; i++) {
    const Elf64_Phdr *ph = phdr(buf, eh, i);
    if (ph->p_type != PT_LOAD)
      continue;
    if (!check_segment(ph, size, ops))
      return 0;
    if (ph->p_memsz == 0) /* gABI: p_memsz may be 0. Nothing to place */
      continue;
    /*
     * PT_LOAD segments must not overlap where they are placed (our own rule; the
     * gABI does not define the contents of p_paddr. If they overlapped, a later one
     * would overwrite an earlier one). Earlier PT_LOADs have passed check_segment,
     * so the sums do not overflow
     */
    for (uint64_t j = 0; j < i; j++) {
      const Elf64_Phdr *q = phdr(buf, eh, j);
      if (q->p_type == PT_LOAD &&
          overlaps(ph->p_paddr, ph->p_memsz, q->p_paddr, q->p_memsz)) {
        ops->fail("PT_LOAD at %#lx-%#lx overlaps PT_LOAD at %#lx-%#lx",
                  ph->p_paddr, ph->p_paddr + ph->p_memsz, q->p_paddr,
                  q->p_paddr + q->p_memsz);
        return 0;
      }
    }
    if (ph->p_paddr < img->start)
      img->start = ph->p_paddr;
    if (ph->p_paddr + ph->p_memsz > img->end)
      img->end = ph->p_paddr + ph->p_memsz;
    img->segments++;
    /*
     * The entry point is inside one of the placed PT_LOADs. In the gABI e_entry is
     * a virtual address, but this loader jumps with the firmware's identity mapping
     * still in place, so it is treated as a physical address (our rule)
     */
    if (eh->e_entry >= ph->p_paddr && eh->e_entry - ph->p_paddr < ph->p_memsz)
      entry_ok = 1;
  }

  if (img->segments == 0) {
    ops->fail("no PT_LOAD in the ELF");
    return 0;
  }
  if (!entry_ok) {
    ops->fail("entry %#lx is outside the loaded segments", eh->e_entry);
    return 0;
  }
  img->entry = eh->e_entry;
  return 1;
}

/* Places one checked PT_LOAD. Returns 1 on success */
static int load_segment(const unsigned char *buf, const Elf64_Phdr *ph,
                        const struct elf_load_ops *ops) {
  /*
   * Allocates from the start of the page containing p_paddr to the end of the page
   * containing p_paddr + p_memsz. The page count is rounded up without an add that
   * could overflow
   */
  uint64_t start = ph->p_paddr & ~(uint64_t)(ELF_PAGE_SIZE - 1);
  uint64_t len = ph->p_paddr + ph->p_memsz - start;
  uint64_t pages = len / ELF_PAGE_SIZE + (len % ELF_PAGE_SIZE != 0);
  void *where;
  if (!ops->alloc_pages(ops->ctx, start, pages, &where)) {
    ops->fail("memory %#lx-%#lx is in use", start, start + pages * ELF_PAGE_SIZE);
    return 0;
  }

  /* Copy from the file and fill the rest (.bss) with 0 */
  unsigned char *dst = (unsigned char *)where + (ph->p_paddr - start);
  for (uint64_t j = 0; j < ph->p_filesz; j++)
    dst[j] = buf[ph->p_offset + j];
  for (uint64_t j = ph->p_filesz; j < ph->p_memsz; j++)
    dst[j] = 0;
  return 1;
}

int elf_load(const unsigned char *buf, uint64_t size,
             const struct elf_load_ops *ops, struct elf_image *img) {
  const Elf64_Ehdr *eh = (const Elf64_Ehdr *)buf;

  if (!elf_check(buf, size, ops, img))
    return 0;
  for (uint64_t i = 0; i < eh->e_phnum; i++) {
    const Elf64_Phdr *ph = phdr(buf, eh, i);
    if (ph->p_type == PT_LOAD && ph->p_memsz != 0 && !load_segment(buf, ph, ops))
      return 0;
  }
  return 1;
}
