/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 hidetzu
 *
 * A small text renderer that draws ASCII characters on the screen (framebuffer).
 * Does not depend on UEFI (so it can be tested on the host: test/screen_test.c).
 *
 * The screen, minus a margin around it, is split into character cells (8x16 pixels
 * times scale), filled from the top left.
 *   - At the right edge, the next character goes to the next line (wrapping)
 *   - Past the bottom edge, writing continues from the top line (rolling over).
 *     After rolling over, the line being written and the line after it are cleared
 *     with the background color. The cleared line marks the boundary between the
 *     newest line and the older ones
 *   - The framebuffer is never read (reading it is very slow on a real Mac; see
 *     "Read the framebuffer or redraw?" in docs/internals.md)
 *   - Nothing is written outside the screen or in the padding at the end of each
 *     row (the difference between stride and width)
 *   - Only visible ASCII (0x20-0x7E) is drawn; anything else becomes '?'. '\n' is a
 *     newline, '\r' goes to the start of the line
 */
#pragma once

#include <stdint.h>

/* Text colors */
enum screen_color {
  SCREEN_TEXT, /* normal text */
  SCREEN_OK,   /* the OK of [ OK ] (green) */
  SCREEN_FAIL, /* the FAIL of [FAIL] (red) */
  SCREEN_NCOLORS
};

struct screen {
  volatile uint32_t *fb;
  uint32_t width, height, stride; /* in pixels. stride is pixels per row (>= width) */
  uint32_t scale;                 /* one font pixel is drawn as scale x scale pixels */
  uint32_t margin;                /* margin around the text (pixels) */
  uint32_t cols, rows;            /* number of cells */
  uint32_t col, row;              /* cell for the next character */
  int wrapped;                    /* has rolled over from the bottom to the top */
  uint32_t bg;                    /* background color */
  uint32_t palette[SCREEN_NCOLORS];
  uint32_t fg; /* current text color */
};

/*
 * Sets up the screen at fb and paints it all with the background color. If bgr is
 * nonzero, byte 0 of a pixel is blue (UEFI PixelBlueGreenRedReserved8BitPerColor);
 * if 0, red (PixelRedGreenBlueReserved8BitPerColor). If not even one character fits,
 * or stride is smaller than width, writes nothing and returns 0
 */
int screen_init(struct screen *s, volatile uint32_t *fb, uint32_t width, uint32_t height,
                uint32_t stride, int bgr);

void screen_set_color(struct screen *s, enum screen_color color);
void screen_putc(struct screen *s, char ch);
void screen_puts(struct screen *s, const char *str);
