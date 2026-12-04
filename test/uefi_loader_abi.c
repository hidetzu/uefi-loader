/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Checks the layout of ../include/uefi_loader.h for both the loader's target
 * (MS ABI) and the kernel's target (System V ABI).
 * The _Static_assert lines for field offsets and sizes are in the header; this file
 * makes both targets compile them, and checks the byte order of magic.
 * Run make test-abi in uefi-loader/. Produces nothing.
 */
#include "uefi_loader.h"

#define MAGIC_BYTE(i) ((UEFI_LOADER_MAGIC >> ((i) * 8)) & 0xff)
_Static_assert(MAGIC_BYTE(0) == 'U' && MAGIC_BYTE(1) == 'E' && MAGIC_BYTE(2) == 'F' &&
                   MAGIC_BYTE(3) == 'I' && MAGIC_BYTE(4) == '-' && MAGIC_BYTE(5) == 'L' &&
                   MAGIC_BYTE(6) == 'D' && MAGIC_BYTE(7) == 'R',
               "magic reads \"UEFI-LDR\" in memory");
