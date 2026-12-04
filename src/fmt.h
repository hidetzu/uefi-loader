/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Formatted strings (a small printf). Used by the loader's output (console.c).
 *
 * Conversions:
 *   %s        string
 *   %u        unsigned int (decimal)
 *   %x        unsigned int (hexadecimal)
 *   %lu, %lx  64-bit integers
 *   %%        a literal %
 * Allowed after % (in this order):
 *   -      left-justify (pad on the right with spaces), e.g. %-18s
 *   #      prefix hexadecimal with 0x, e.g. %#lx
 *   0      when right-justifying, pad on the left with 0, e.g. %02x
 *   width  pad if shorter than this
 * Unknown conversions are printed as they are.
 */
#pragma once

#include <stdarg.h>
#include <stddef.h>

/*
 * Write to buf (size bytes), truncating if it does not fit. Always ends with \0.
 * Returns the number of characters produced (not counting \0).
 */
size_t vformat(char *buf, size_t size, const char *fmt, va_list ap);
