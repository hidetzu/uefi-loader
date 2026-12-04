/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * memset and memcpy.
 *
 * The loader does not link a standard library (/nodefaultlib in the Makefile). Still, the
 * compiler may emit calls to memset or memcpy where it zeroes or copies arrays and
 * structures. They are provided here for that case.
 *
 * rep stosb and rep movsb leave the work to the CPU. The direction flag (DF) is assumed
 * to be 0 (UEFI calls applications with DF=0. Specification 2.11, 2.3.4).
 */
#include <stddef.h>

void *memset(void *dst, int c, size_t n) {
  void *d = dst;
  __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
  return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
  void *d = dst;
  __asm__ volatile("rep movsb" : "+D"(d), "+S"(src), "+c"(n) : : "memory");
  return dst;
}
