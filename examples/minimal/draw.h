/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Reads the handoff structure (uefi_loader.h) and draws on the screen.
 * Called from both the kernel (kernel.c) and the host test (test/draw_test.c),
 * so it uses neither assembly nor library functions.
 */
#pragma once

#include "uefi_loader.h"

/* The result of minimal_draw: how far it could read, and what it drew */
enum minimal_draw_result {
  DRAW_OK = 0,      /* filled the background and drew the squares */
  DRAW_NO_INFO,     /* info is 0 */
  DRAW_BAD_MAGIC,   /* wrong magic. Reads nothing */
  DRAW_BAD_VERSION, /* unknown version. Reads nothing beyond the first 16 bytes */
  DRAW_BAD_SIZE,    /* size is smaller than the first 16 bytes */
  DRAW_NO_FB,       /* the screen fields are not within size, or fb_base is 0 */
  DRAW_BAD_FORMAT,  /* fb_format is neither RGBX nor BGRX */
  DRAW_BAD_GEOMETRY /* fb_pitch or fb_size is too small for the width and height */
};

/* The layout of the drawing ("What is drawn on the screen" in README.md) */
#define DRAW_MARGIN 16 /* pixels from the edge of the screen to the squares */
#define DRAW_BOX 16    /* pixels on each side of a square */
#define DRAW_GAP 8     /* gap between squares */

/* Colors (0xRRGGBB: red, green, blue) */
#define DRAW_COLOR_BG 0x103050     /* background: navy */
#define DRAW_COLOR_MMAP 0xf0f0f0   /* one square per memory map entry: white */
#define DRAW_COLOR_MODULE 0xf0a020 /* one square per module: orange */
#define DRAW_COLOR_RSDP 0x40c040   /* a square in the top right if acpi_rsdp is set: green (red if not) */
#define DRAW_COLOR_NO_RSDP 0xc04040

enum minimal_draw_result minimal_draw(const struct uefi_loader_info *info);

/* Turn 0xRRGGBB into a 32-bit pixel in the order of fb_format (also used by the test) */
uint32_t minimal_pixel(uint32_t fb_format, uint32_t rgb);
