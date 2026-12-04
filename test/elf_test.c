/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Tests elf_load on the host (Linux). Run make test-elf in uefi-loader/.
 *
 * Passes the ELF files of test/cases.h (one valid, and others broken in one place
 * each) through elf_load, and checks whether they load or are refused for the
 * expected reason. The page allocator is fake: [T_BASE, T_BASE + ARENA) is mapped
 * onto a host malloc block, and anything outside the range or already allocated is
 * refused (mimicking AllocatePages(AllocateAddress)).
 * Refusing cases also check that nothing was allocated (all checks come before any
 * allocation). Built with ASan and UBSan, so reading outside the file stops at once.
 *
 *   loader-elf-test          run all the tests above
 *   loader-elf-test FILE     pass a real ELF (kernel.elf etc.) to elf_check and print the result
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "elf_load.h"
#include "cases.h"

#define ARENA 0x10000ULL

static unsigned char *arena;
static uint64_t used_lo[16], used_hi[16];
static int nused;
static char last_fail[256];

static void t_fail(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(last_fail, sizeof(last_fail), fmt, ap);
  va_end(ap);
}

static int t_alloc(void *ctx, uint64_t addr, uint64_t pages, void **where) {
  (void)ctx;
  if (addr < T_BASE || addr - T_BASE > ARENA ||
      pages > (ARENA - (addr - T_BASE)) / ELF_PAGE_SIZE)
    return 0;
  uint64_t hi = addr + pages * ELF_PAGE_SIZE;
  for (int i = 0; i < nused; i++)
    if (addr < used_hi[i] && used_lo[i] < hi)
      return 0;
  used_lo[nused] = addr;
  used_hi[nused++] = hi;
  *where = arena + (addr - T_BASE);
  return 1;
}

static const struct elf_load_ops ops = {t_alloc, t_fail, NULL};

static int failed;

static void check(int cond, const char *name, const char *what) {
  if (!cond) {
    printf("FAIL %s: %s\n", name, what);
    failed++;
  }
}

/* Runs one test. [busy_lo, busy_hi) can be allocated beforehand (memory the firmware is using) */
static void run(const char *name, void (*make)(struct t_elf *), const char *want,
                uint64_t busy_lo, uint64_t busy_hi) {
  struct t_elf *e = malloc(sizeof(*e));
  t_good(e);
  make(e);
  /* Copy into a block of exactly the right size. Reading even one byte outside stops ASan */
  unsigned char *buf = malloc(e->size);
  memcpy(buf, e->b, e->size);
  memset(arena, 0xee, ARENA);
  nused = 0;
  if (busy_hi) {
    used_lo[0] = busy_lo;
    used_hi[0] = busy_hi;
    nused = 1;
  }
  int busy = nused;
  last_fail[0] = 0;

  struct elf_image img;
  int r = elf_load(buf, e->size, &ops, &img);
  int before = failed;
  if (want == NULL) {
    check(r == 1, name, last_fail);
    check(img.entry == T_BASE + 0x10, name, "entry");
    check(img.start == T_BASE && img.end == T_BASE + 0x3800, name, "start, end");
    check(img.segments == 2, name, "segments");
    check(nused - busy == 2 && used_lo[busy] == T_BASE &&
              used_hi[busy] == T_BASE + 0x1000 &&
              used_lo[busy + 1] == T_BASE + 0x2000 &&
              used_hi[busy + 1] == T_BASE + 0x4000,
          name, "pages borrowed");
    int same = 1, zero = 1;
    for (int i = 0; i < 0x100; i++)
      same &= arena[i] == (unsigned char)(0xa0 + i) &&
              arena[0x2000 + i] == (unsigned char)(0xb0 + i);
    for (int i = 0x2100; i < 0x3800; i++)
      zero &= arena[i] == 0;
    check(same, name, "copied bytes");
    check(zero, name, ".bss is not zero");
  } else {
    check(r == 0, name, "was loaded");
    check(strstr(last_fail, want) != NULL, name, "reason");
    /* Refused by a check: nothing allocated. Refused while allocating is different (in-use below) */
    if (strstr(want, "in use") == NULL)
      check(nused == busy, name, "borrowed pages before refusing");
  }
  printf("%s %-12s %s\n", failed == before ? "ok  " : "FAIL", name,
         r ? "loaded" : last_fail);
  free(buf);
  free(e);
}

/* Checks a real ELF (does not load it) */
static int check_file(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) {
    perror(path);
    return 1;
  }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  rewind(f);
  unsigned char *buf = malloc(n > 0 ? n : 1);
  if (n < 0 || fread(buf, 1, n, f) != (size_t)n) {
    perror(path);
    return 1;
  }
  fclose(f);
  struct elf_image img;
  last_fail[0] = 0;
  int r = elf_check(buf, (uint64_t)n, &ops, &img);
  if (r)
    printf("%s: ok, %#lx-%#lx (%lu segments), entry %#lx\n", path, img.start,
           img.end, img.segments, img.entry);
  else
    printf("%s: refused: %s\n", path, last_fail);
  free(buf);
  return !r;
}

int main(int argc, char **argv) {
  if (argc > 1)
    return check_file(argv[1]);
  arena = malloc(ARENA);
  for (unsigned i = 0; i < T_NCASES; i++)
    run(t_cases[i].name, t_cases[i].make, t_cases[i].want, 0, 0);
  /* The firmware is using B's destination. The checks pass; allocation refuses */
  run("in-use", t_none, "memory 0x202000-0x204000 is in use", T_BASE + 0x3000,
      T_BASE + 0x4000);
  free(arena);
  if (failed) {
    printf("test-loader-elf: %d FAILED\n", failed);
    return 1;
  }
  printf("all ok (%u cases)\n", (unsigned)T_NCASES + 1);
  return 0;
}
