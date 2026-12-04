/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Tests draw.c on the host. Builds a struct uefi_loader_info in host memory, takes the
 * "screen" from host memory as well (malloc), calls minimal_draw, and looks at the pixels.
 *
 * Runs under AddressSanitizer and UndefinedBehaviorSanitizer (the test target of the Makefile).
 * The handoff structure and the screen are malloc'ed at exactly their size, so any read or
 * write beyond what the rules allow stops ASan at once. The negative controls (wrong magic,
 * unknown version, small size) use this to show that the code does not read further.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../draw.h"

static int failures;

#define CHECK(cond, ...)                                  \
  do {                                                    \
    if (!(cond)) {                                        \
      printf("FAIL %s:%d: ", __func__, __LINE__);         \
      printf(__VA_ARGS__);                                \
      printf("\n");                                       \
      failures++;                                         \
    }                                                     \
  } while (0)

/* The value put outside the visible screen (the gap after each row). It stays if nothing is drawn there */
#define SENTINEL 0xa5

/*
 * The screen size used by the negative controls. Wide enough for squares (at least one square
 * fits after taking away two DRAW_MARGINs and the right column). If it were narrower, drawing
 * would never reach the squares, and reading beyond size could not be tested
 */
#define W 160
#define H 120
_Static_assert(W > 2 * DRAW_MARGIN + 2 * (DRAW_BOX + DRAW_GAP), "W is too narrow");

struct fb {
  uint8_t *mem;
  uint32_t width, height, pitch, format;
  uint64_t size;
};

static struct fb fb_new(uint32_t width, uint32_t height, uint32_t pitch, uint32_t format) {
  struct fb f = {.width = width, .height = height, .pitch = pitch, .format = format};
  f.size = (uint64_t)pitch * height;
  f.mem = malloc(f.size);
  memset(f.mem, SENTINEL, f.size);
  return f;
}

static uint32_t px(const struct fb *f, uint32_t x, uint32_t y) {
  uint32_t v;
  memcpy(&v, f->mem + (uint64_t)y * f->pitch + (uint64_t)x * 4, 4);
  return v;
}

/* Whether nothing was written to the screen (everything is still SENTINEL) */
static int untouched(const struct fb *f) {
  for (uint64_t i = 0; i < f->size; i++)
    if (f->mem[i] != SENTINEL)
      return 0;
  return 1;
}

/* How many squares of color rgb are on row y, from the left (counts runs DRAW_BOX wide) */
static int count_boxes(const struct fb *f, uint32_t y, uint32_t rgb) {
  uint32_t want = minimal_pixel(f->format, rgb);
  int n = 0;
  uint32_t run = 0;
  for (uint32_t x = 0; x < f->width; x++) {
    if (px(f, x, y) == want) {
      run++;
      continue;
    }
    if (run == DRAW_BOX)
      n++;
    run = 0;
  }
  if (run == DRAW_BOX)
    n++;
  return n;
}

/* Build a handoff structure with every field set, in a malloc of exactly size bytes */
static struct uefi_loader_info *info_new(uint32_t size, const struct fb *f, uint64_t mmap_entries,
                                         uint32_t modules, uint64_t rsdp) {
  struct uefi_loader_info full = {
      .magic = UEFI_LOADER_MAGIC,
      .version = UEFI_LOADER_VERSION,
      .size = size,
      .fb_base = f ? (uint64_t)(uintptr_t)f->mem : 0,
      .fb_size = f ? f->size : 0,
      .fb_width = f ? f->width : 0,
      .fb_height = f ? f->height : 0,
      .fb_pitch = f ? f->pitch : 0,
      .fb_format = f ? f->format : 0,
      .mmap_base = 0x1000, /* only drawn, so the map contents are not read */
      .mmap_size = mmap_entries * 48,
      .mmap_desc_size = 48,
      .mmap_desc_version = 1,
      .acpi_rsdp = rsdp,
      .module_count = modules,
      .module_entry_size = sizeof(struct uefi_loader_module),
  };
  uint32_t alloc = size < sizeof(full) ? size : sizeof(full);
  struct uefi_loader_info *info = malloc(alloc);
  memcpy(info, &full, alloc);
  return info;
}

/* Whether the gap after each row (pitch - width * 4 bytes) is still SENTINEL */
static int padding_untouched(const struct fb *f) {
  for (uint32_t y = 0; y < f->height; y++)
    for (uint32_t i = f->width * 4; i < f->pitch; i++)
      if (f->mem[(uint64_t)y * f->pitch + i] != SENTINEL)
        return 0;
  return 1;
}

/* A valid structure: background color, white squares per map entry, orange squares per module, green in the top right */
static void test_draw(uint32_t format, const char *name) {
  struct fb f = fb_new(320, 200, 320 * 4 + 64, format); /* a 64-byte gap after each row */
  struct uefi_loader_info *info = info_new(sizeof(*info), &f, 7, 3, 0xe0000);
  enum minimal_draw_result r = minimal_draw(info);
  CHECK(r == DRAW_OK, "%s: result %d", name, r);

  CHECK(px(&f, 0, 0) == minimal_pixel(format, DRAW_COLOR_BG), "%s: bg at (0,0) = %08x", name,
        px(&f, 0, 0));
  CHECK(px(&f, 319, 199) == minimal_pixel(format, DRAW_COLOR_BG), "%s: bg at the corner", name);

  /* 7 white squares on the first row (y = DRAW_MARGIN), 3 orange squares two rows below */
  uint32_t step = DRAW_BOX + DRAW_GAP;
  CHECK(count_boxes(&f, DRAW_MARGIN, DRAW_COLOR_MMAP) == 7, "%s: mmap boxes %d", name,
        count_boxes(&f, DRAW_MARGIN, DRAW_COLOR_MMAP));
  CHECK(count_boxes(&f, DRAW_MARGIN + 2 * step, DRAW_COLOR_MODULE) == 3, "%s: module boxes %d",
        name, count_boxes(&f, DRAW_MARGIN + 2 * step, DRAW_COLOR_MODULE));
  CHECK(px(&f, 320 - DRAW_MARGIN - 1, DRAW_MARGIN) == minimal_pixel(format, DRAW_COLOR_RSDP),
        "%s: rsdp box", name);
  CHECK(padding_untouched(&f), "%s: wrote into the row padding", name);
  free(info);
  free(f.mem);
}

/* Check at the byte level that RGBX and BGRX swap the order (without trusting minimal_pixel) */
static void test_byte_order(void) {
  struct fb f = fb_new(W, H, W * 4, UEFI_LOADER_FB_RGBX);
  struct uefi_loader_info *info = info_new(sizeof(*info), &f, 0, 0, 0);
  CHECK(minimal_draw(info) == DRAW_OK, "rgbx");
  /* Background 0x103050: 10 30 50 for RGBX, 50 30 10 for BGRX */
  CHECK(f.mem[0] == 0x10 && f.mem[1] == 0x30 && f.mem[2] == 0x50, "rgbx bytes %02x %02x %02x",
        f.mem[0], f.mem[1], f.mem[2]);
  free(info);
  free(f.mem);

  f = fb_new(W, H, W * 4, UEFI_LOADER_FB_BGRX);
  info = info_new(sizeof(*info), &f, 0, 0, 0);
  CHECK(minimal_draw(info) == DRAW_OK, "bgrx");
  CHECK(f.mem[0] == 0x50 && f.mem[1] == 0x30 && f.mem[2] == 0x10, "bgrx bytes %02x %02x %02x",
        f.mem[0], f.mem[1], f.mem[2]);
  free(info);
  free(f.mem);
}

/* Even with more squares than fit, nothing is written outside the screen (ASan watches) */
static void test_many(void) {
  struct fb f = fb_new(100, 80, 100 * 4, UEFI_LOADER_FB_BGRX);
  struct uefi_loader_info *info = info_new(sizeof(*info), &f, 1000000, 0xffffffff, 0);
  CHECK(minimal_draw(info) == DRAW_OK, "many");
  CHECK(px(&f, 100 - DRAW_MARGIN - 1, DRAW_MARGIN) == minimal_pixel(f.format, DRAW_COLOR_NO_RSDP),
        "many: no-rsdp box");
  free(info);
  free(f.mem);

  /* A screen too narrow for even one square */
  f = fb_new(8, 8, 8 * 4, UEFI_LOADER_FB_RGBX);
  info = info_new(sizeof(*info), &f, 5, 5, 0);
  CHECK(minimal_draw(info) == DRAW_OK, "tiny");
  free(info);
  free(f.mem);
}

/* Negative control: wrong magic draws nothing and reads only the first 8 bytes */
static void test_bad_magic(void) {
  struct fb f = fb_new(W, H, W * 4, UEFI_LOADER_FB_RGBX);
  struct uefi_loader_info *full = info_new(sizeof(*full), &f, 3, 1, 0);
  full->magic ^= 1;
  CHECK(minimal_draw(full) == DRAW_BAD_MAGIC, "bad magic");
  CHECK(untouched(&f), "bad magic: drew something");
  free(full);

  /* A structure of only 8 bytes. Reading past magic stops ASan */
  uint64_t *only_magic = malloc(8);
  *only_magic = 0x1234;
  CHECK(minimal_draw((const struct uefi_loader_info *)only_magic) == DRAW_BAD_MAGIC,
        "bad magic (8 bytes)");
  free(only_magic);
  CHECK(minimal_draw(NULL) == DRAW_NO_INFO, "null info");
  free(f.mem);
}

/* Negative control: an unknown version reads nothing beyond the first 16 bytes */
static void test_bad_version(void) {
  struct fb f = fb_new(W, H, W * 4, UEFI_LOADER_FB_RGBX);
  /* size claims the full structure, but only 16 bytes are allocated. Reading from byte 17 on stops ASan */
  struct uefi_loader_info *info = info_new(16, &f, 3, 1, 0);
  info->version = UEFI_LOADER_VERSION + 1;
  info->size = sizeof(struct uefi_loader_info);
  CHECK(minimal_draw(info) == DRAW_BAD_VERSION, "bad version");
  CHECK(untouched(&f), "bad version: drew something");
  free(info);
  free(f.mem);
}

/* Negative control: with a small size, the fields beyond it are not read */
static void test_small_size(void) {
  struct fb f = fb_new(W, H, W * 4, UEFI_LOADER_FB_RGBX);

  /* Header only (16 bytes): no screen fields, so nothing is drawn */
  struct uefi_loader_info *info = info_new(16, &f, 3, 1, 0);
  CHECK(minimal_draw(info) == DRAW_NO_FB, "size 16");
  CHECK(untouched(&f), "size 16: drew something");
  free(info);

  /* Up to one byte short of the end of fb_format: still nothing is drawn */
  uint32_t upto_format = offsetof(struct uefi_loader_info, fb_format) + 3;
  info = info_new(upto_format, &f, 3, 1, 0);
  CHECK(minimal_draw(info) == DRAW_NO_FB, "size %u", upto_format);
  CHECK(untouched(&f), "size %u: drew something", upto_format);
  free(info);

  /* Up to the screen fields (48 bytes): the background is filled, but no map, module or rsdp squares */
  uint32_t upto_fb = offsetof(struct uefi_loader_info, mmap_base);
  info = info_new(upto_fb, &f, 3, 1, 0);
  CHECK(minimal_draw(info) == DRAW_OK, "size %u", upto_fb);
  CHECK(px(&f, 0, 0) == minimal_pixel(f.format, DRAW_COLOR_BG), "size %u: bg", upto_fb);
  CHECK(count_boxes(&f, DRAW_MARGIN, DRAW_COLOR_MMAP) == 0, "size %u: mmap boxes", upto_fb);
  CHECK(px(&f, W - DRAW_MARGIN - 1, DRAW_MARGIN) == minimal_pixel(f.format, DRAW_COLOR_BG),
        "size %u: rsdp box drawn", upto_fb);
  free(info);

  /*
   * Up to the memory map fields (76 bytes): white squares are drawn, but the acpi_rsdp and
   * module fields are not read (reading them stops ASan)
   */
  uint32_t upto_mmap = offsetof(struct uefi_loader_info, reserved0);
  info = info_new(upto_mmap, &f, 3, 1, 0);
  memset(f.mem, SENTINEL, f.size);
  CHECK(minimal_draw(info) == DRAW_OK, "size %u", upto_mmap);
  CHECK(count_boxes(&f, DRAW_MARGIN, DRAW_COLOR_MMAP) == 3, "size %u: mmap boxes %d", upto_mmap,
        count_boxes(&f, DRAW_MARGIN, DRAW_COLOR_MMAP));
  CHECK(px(&f, W - DRAW_MARGIN - 1, DRAW_MARGIN) == minimal_pixel(f.format, DRAW_COLOR_BG),
        "size %u: rsdp box drawn", upto_mmap);
  free(info);

  /* A size smaller than the header means a broken structure, which is not read */
  info = info_new(16, &f, 0, 0, 0);
  info->size = 8;
  memset(f.mem, SENTINEL, f.size);
  CHECK(minimal_draw(info) == DRAW_BAD_SIZE, "size 8");
  CHECK(untouched(&f), "size 8: drew something");
  free(info);
  free(f.mem);
}

/* No screen, or a screen whose geometry makes no sense: nothing is drawn */
static void test_bad_fb(void) {
  struct uefi_loader_info *info = info_new(sizeof(*info), NULL, 3, 1, 0);
  CHECK(minimal_draw(info) == DRAW_NO_FB, "fb_base 0");
  free(info);

  struct fb f = fb_new(W, H, W * 4, 2 /* PixelBitMask */);
  info = info_new(sizeof(*info), &f, 3, 1, 0);
  CHECK(minimal_draw(info) == DRAW_BAD_FORMAT, "format 2");
  CHECK(untouched(&f), "format 2: drew something");

  /* Break one field at a time and restore it. The other fields are valid, so each rejection is due to that one field */
  info->fb_format = UEFI_LOADER_FB_RGBX;
  info->fb_pitch = (W - 1) * 4; /* too short for the width */
  CHECK(minimal_draw(info) == DRAW_BAD_GEOMETRY, "short pitch");
  info->fb_pitch = W * 4 + 2; /* not a multiple of a pixel (4 bytes) */
  info->fb_size = (uint64_t)info->fb_pitch * H; /* so that fb_size is not the reason for rejection */
  CHECK(minimal_draw(info) == DRAW_BAD_GEOMETRY, "pitch not a multiple of 4");
  info->fb_pitch = W * 4;
  info->fb_size = f.size - 1; /* too small for the height */
  CHECK(minimal_draw(info) == DRAW_BAD_GEOMETRY, "short fb_size");
  info->fb_size = f.size;
  info->fb_width = 0;
  CHECK(minimal_draw(info) == DRAW_BAD_GEOMETRY, "width 0");
  CHECK(untouched(&f), "bad geometry: drew something");

  /* Positive control: with everything restored it draws (showing the rejections above were due to the broken field) */
  info->fb_width = W;
  CHECK(minimal_draw(info) == DRAW_OK, "restored geometry");
  CHECK(!untouched(&f), "restored geometry: drew nothing");
  free(info);
  free(f.mem);
}

int main(void) {
  test_draw(UEFI_LOADER_FB_RGBX, "rgbx");
  test_draw(UEFI_LOADER_FB_BGRX, "bgrx");
  test_byte_order();
  test_many();
  test_bad_magic();
  test_bad_version();
  test_small_size();
  test_bad_fb();
  if (failures) {
    printf("draw_test: %d failure(s)\n", failures);
    return 1;
  }
  printf("draw_test: all ok\n");
  return 0;
}
