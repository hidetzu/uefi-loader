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

/*
 * Whether [a, a + n) and [b, b + m) touch a common ELF_PAGE_SIZE page. Call only
 * with n and m not 0, and after checking neither sum overflows. Compares page
 * numbers (first and last page of each range), so nothing is rounded up past 2^64
 */
static int shares_page(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
  uint64_t a_first = a / ELF_PAGE_SIZE, a_last = (a + n - 1) / ELF_PAGE_SIZE;
  uint64_t b_first = b / ELF_PAGE_SIZE, b_last = (b + m - 1) / ELF_PAGE_SIZE;
  return a_first <= b_last && b_first <= a_last;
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
   * The program headers are read in place as Elf64_Phdr (phdr below), so the table
   * must start at a multiple of the structure's alignment (8). buf itself comes from
   * the firmware's pool (8-aligned) or malloc. x86-64 would read an unaligned table
   * anyway, but in C that is undefined behavior, so it is refused (our rule; ld.lld
   * puts the table at 64, right after the header)
   */
  if (eh->e_phoff % _Alignof(Elf64_Phdr) != 0) {
    ops->fail("e_phoff %#lx is not a multiple of %lu (the alignment of Elf64_Phdr)",
              eh->e_phoff, (uint64_t)_Alignof(Elf64_Phdr));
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
     * PT_LOAD segments must not share a page where they are placed (our own rule;
     * the gABI does not define the contents of p_paddr). Each PT_LOAD is allocated
     * as whole pages (load_segment), so a second segment in the same page would
     * only fail later, at allocation, after the first one was placed. Refusing here
     * keeps the promise that nothing is allocated when a check fails. This also
     * covers overlapping bytes. Earlier PT_LOADs have passed check_segment, so the
     * sums do not overflow
     */
    for (uint64_t j = 0; j < i; j++) {
      const Elf64_Phdr *q = phdr(buf, eh, j);
      if (q->p_type == PT_LOAD && q->p_memsz != 0 &&
          shares_page(ph->p_paddr, ph->p_memsz, q->p_paddr, q->p_memsz)) {
        ops->fail("PT_LOAD at %#lx-%#lx shares a 4 KiB page with PT_LOAD at %#lx-%#lx",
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
