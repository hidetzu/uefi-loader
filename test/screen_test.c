/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 hidetzu
 *
 * Tests screen drawing (src/screen.c) on the host (Linux). Run make test-screen
 * in uefi-loader/.
 *
 * The screen is malloc'ed memory (stride x height pixels, exactly that size). It is
 * first filled with a marker (SENTINEL), and after drawing the test checks that:
 *   - the padding after each row (x from width to stride) still holds the marker
 *     (was not written)
 *   - every pixel on the screen is painted, and outside the text area (the cells
 *     inside the margin) it is still the background color
 *   - glyph pixels match the font bits and colors (RGB and BGR order)
 *   - wrapping at the right edge, rolling over from the bottom to the top, and how
 *     lines are cleared after rolling over, all work
 *   - a screen that is too small, or whose stride is smaller than width, is refused
 *     and nothing is written
 * Writing outside the screen stops ASan at once.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font8x16.h"
#include "screen.h"

#define SENTINEL 0xdeadbeefu

struct fake {
  uint32_t *mem;
  uint32_t width, height, stride;
};

static int failed;
static const char *current;

static void check(int cond, const char *what) {
  if (!cond) {
    printf("FAIL %s: %s\n", current, what);
    failed++;
  }
}

static struct fake fake_new(uint32_t width, uint32_t height, uint32_t stride) {
  struct fake f = {malloc((size_t)stride * height * sizeof(uint32_t)), width, height, stride};
  for (size_t i = 0; i < (size_t)stride * height; i++)
    f.mem[i] = SENTINEL;
  return f;
}

static uint32_t at(const struct fake *f, uint32_t x, uint32_t y) {
  return f->mem[(size_t)y * f->stride + x];
}

static int init(struct screen *s, const struct fake *f, int bgr) {
  return screen_init(s, f->mem, f->width, f->height, f->stride, bgr);
}

/* Padding keeps the marker, the screen is painted, and outside the text area is background */
static void check_frame(const struct fake *f, const struct screen *s) {
  uint32_t x1 = s->margin + s->cols * FONT_WIDTH * s->scale;
  uint32_t y1 = s->margin + s->rows * FONT_HEIGHT * s->scale;
  int gap = 1, painted = 1, outside = 1;

  check(x1 <= f->width - s->margin && y1 <= f->height - s->margin, "text area within margins");
  for (uint32_t y = 0; y < f->height; y++)
    for (uint32_t x = 0; x < f->stride; x++) {
      uint32_t v = at(f, x, y);
      if (x >= f->width) {
        gap &= v == SENTINEL;
        continue;
      }
      painted &= v != SENTINEL;
      if (x < s->margin || x >= x1 || y < s->margin || y >= y1)
        outside &= v == s->bg;
    }
  check(gap, "wrote into the gap after a line (width..stride)");
  check(painted, "left a pixel unpainted");
  check(outside, "drew outside the text area");
}

/* Whether cell (col, row) shows character c in color. c == 0 means blank (all background) */
static int cell_is(const struct fake *f, const struct screen *s, uint32_t col, uint32_t row,
                   char c, uint32_t color) {
  uint32_t x0 = s->margin + col * FONT_WIDTH * s->scale;
  uint32_t y0 = s->margin + row * FONT_HEIGHT * s->scale;
  for (uint32_t y = 0; y < FONT_HEIGHT * s->scale; y++)
    for (uint32_t x = 0; x < FONT_WIDTH * s->scale; x++) {
      int on = c && (font8x16[c - FONT_FIRST][y / s->scale] & (0x80 >> (x / s->scale)));
      if (at(f, x0 + x, y0 + y) != (on ? color : s->bg))
        return 0;
    }
  return 1;
}

static void test_too_small(void) {
  struct screen s;
  current = "too-small";
  /* Without the margins (8 pixels each), one character (8x16) does not fit */
  struct fake f = fake_new(23, 31, 23);
  check(!init(&s, &f, 0), "accepted a screen without room for one character");
  for (size_t i = 0; i < (size_t)f.stride * f.height; i++)
    if (f.mem[i] != SENTINEL) {
      check(0, "wrote to a refused screen");
      break;
    }
  free(f.mem);

  current = "stride<width";
  f = fake_new(64, 48, 60);
  check(!init(&s, &f, 0), "accepted stride < width");
  free(f.mem);

  current = "one-cell";
  f = fake_new(24, 32, 24);
  check(init(&s, &f, 0) && s.cols == 1 && s.rows == 1, "24x32 is one cell");
  screen_puts(&s, "ab\ncd");
  check(cell_is(&f, &s, 0, 0, 'd', s.palette[SCREEN_TEXT]), "last character in the only cell");
  check_frame(&f, &s);
  free(f.mem);
}

/* Pixel order: byte 0 is red for RGB, blue for BGR */
static void test_glyph(int bgr) {
  struct screen s;
  current = bgr ? "glyph-bgr" : "glyph-rgb";
  struct fake f = fake_new(64, 48, 70); /* 6 x 2 cells, 6 pixels of padding */
  check(init(&s, &f, bgr), "init");
  check(s.cols == 6 && s.rows == 2 && s.scale == 1, "6 x 2 cells at scale 1");
  check(s.palette[SCREEN_FAIL] == (bgr ? 0xff5050u : 0x5050ffu), "red in the pixel order");
  check(s.palette[SCREEN_OK] == (bgr ? 0x50e080u : 0x80e050u), "green in the pixel order");
  screen_set_color(&s, SCREEN_FAIL);
  screen_puts(&s, "A");
  screen_set_color(&s, SCREEN_OK);
  screen_puts(&s, "~\x80\t");
  check(cell_is(&f, &s, 0, 0, 'A', s.palette[SCREEN_FAIL]), "A in red");
  check(cell_is(&f, &s, 1, 0, '~', s.palette[SCREEN_OK]), "~ in green");
  check(cell_is(&f, &s, 2, 0, '?', s.palette[SCREEN_OK]), "0x80 as ?");
  check(cell_is(&f, &s, 3, 0, '?', s.palette[SCREEN_OK]), "tab as ?");
  check(cell_is(&f, &s, 4, 0, 0, 0), "untouched cell is blank");
  check_frame(&f, &s);
  free(f.mem);
}

/* Right edge: writing exactly to the edge and then \n leaves no empty line. Going past moves to the next line */
static void test_wrap_right(void) {
  struct screen s;
  current = "wrap-right";
  struct fake f = fake_new(64, 64, 64); /* 6 x 3 cells */
  check(init(&s, &f, 0), "init");
  uint32_t t = s.palette[SCREEN_TEXT];
  screen_puts(&s, "abcdef\ng");
  check(cell_is(&f, &s, 5, 0, 'f', t), "f at the right edge");
  check(cell_is(&f, &s, 0, 1, 'g', t), "g on the next row, no empty row");
  screen_puts(&s, "\rh");
  check(cell_is(&f, &s, 0, 1, 'h', t), "\\r goes back to the start of the row");
  screen_puts(&s, "ijklmn");
  check(cell_is(&f, &s, 0, 2, 'n', t), "n wrapped to the next row");
  check_frame(&f, &s);
  free(f.mem);
}

/* Bottom edge: go back to the top and clear the line being written and the next one */
static void test_wrap_bottom(void) {
  struct screen s;
  current = "wrap-bottom";
  struct fake f = fake_new(64, 64, 64); /* 6 x 3 cells */
  check(init(&s, &f, 0), "init");
  uint32_t t = s.palette[SCREEN_TEXT];
  screen_puts(&s, "1\n2\n3");
  check(cell_is(&f, &s, 0, 2, '3', t) && !s.wrapped, "3 on the last row, not wrapped yet");
  screen_puts(&s, "\n");
  check(s.row == 0 && s.wrapped, "back to the top");
  check(cell_is(&f, &s, 0, 0, 0, 0) && cell_is(&f, &s, 0, 1, 0, 0), "rows 0 and 1 cleared");
  check(cell_is(&f, &s, 0, 2, '3', t), "row 2 kept");
  screen_puts(&s, "4\n5");
  check(cell_is(&f, &s, 0, 0, '4', t), "4 on row 0");
  check(cell_is(&f, &s, 0, 1, '5', t), "5 on row 1");
  check(cell_is(&f, &s, 0, 2, 0, 0), "row 2 cleared as the gap");
  check_frame(&f, &s);
  free(f.mem);
}

/* At a Mac's size (3360x2100, scale 3), wrap and roll over many times */
static void test_large(void) {
  struct screen s;
  char line[200];
  current = "3360x2100";
  struct fake f = fake_new(3360, 2100, 3392);
  check(init(&s, &f, 1), "init");
  check(s.scale == 3 && s.cols == 138 && s.rows == 42, "138 x 42 cells at scale 3");
  for (int i = 0; i < 100; i++) {
    int n = snprintf(line, sizeof(line), "[ OK ] line %d ", i);
    for (; n < 150 + i % 7; n++)
      line[n] = (char)(0x20 + (n * 7 + i) % 0x60); /* includes 0x7f too */
    line[n] = 0;
    screen_puts(&s, line);
    screen_puts(&s, "\n");
  }
  check_frame(&f, &s);
  free(f.mem);
}

int main(void) {
  test_too_small();
  test_glyph(0);
  test_glyph(1);
  test_wrap_right();
  test_wrap_bottom();
  test_large();
  if (failed) {
    printf("test-loader-screen: %d FAILED\n", failed);
    return 1;
  }
  printf("test-loader-screen: all ok\n");
  return 0;
}
