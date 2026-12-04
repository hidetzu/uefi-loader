/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Reads the handoff structure (uefi_loader.h) and draws on the screen.
 *
 * It reads the structure by the rules in the comment at the top of uefi_loader.h:
 *   1. If magic is wrong, read nothing
 *   2. If version is unknown, read nothing beyond the first 16 bytes (magic, version, size)
 *   3. Read field X only when offsetof(X) + sizeof(X) <= size (HAS)
 *
 * What it draws: fill the whole screen with the background color, then one white square
 * per memory map entry and one orange square per module, and in the top right a green or
 * red square that shows whether acpi_rsdp is set. Squares that do not fit on the screen
 * are not drawn.
 */
#include "draw.h"

/* Whether field lies within the size written by the loader */
#define HAS(info, field)                                                          \
  (offsetof(struct uefi_loader_info, field) + sizeof((info)->field) <= (info)->size)

/* The first 16 bytes (magic, version, size) */
#define HEADER_SIZE (offsetof(struct uefi_loader_info, size) + sizeof(uint32_t))

/* One screen: values read from the handoff structure, after checking */
struct screen {
  volatile uint8_t *base;
  uint32_t width;
  uint32_t height;
  uint32_t pitch; /* bytes per row */
  uint32_t format;
};

uint32_t minimal_pixel(uint32_t fb_format, uint32_t rgb) {
  uint32_t r = (rgb >> 16) & 0xff;
  uint32_t g = (rgb >> 8) & 0xff;
  uint32_t b = rgb & 0xff;
  /* A pixel is 4 bytes. Little endian, so byte 0 is the low 8 bits of the value */
  if (fb_format == UEFI_LOADER_FB_RGBX)
    return r | (g << 8) | (b << 16);
  return b | (g << 8) | (r << 16); /* UEFI_LOADER_FB_BGRX */
}

/*
 * Fill a w x h rectangle at (x, y). The part outside the screen is not drawn
 * (every current caller already keeps it inside the screen; clipping is just in case)
 */
static void fill_rect(const struct screen *s, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      uint32_t rgb) {
  if (x >= s->width || y >= s->height)
    return;
  if (w > s->width - x)
    w = s->width - x;
  if (h > s->height - y)
    h = s->height - y;
  uint32_t px = minimal_pixel(s->format, rgb);
  for (uint32_t j = 0; j < h; j++) {
    volatile uint32_t *row = (volatile uint32_t *)(s->base + (uint64_t)(y + j) * s->pitch);
    for (uint32_t i = 0; i < w; i++)
      row[x + i] = px;
  }
}

/*
 * Draw count squares from (DRAW_MARGIN, *y), wrapping after cols squares per row.
 * Stop on reaching the bottom edge. When done, advance *y to the start of the next row
 */
static void draw_boxes(const struct screen *s, uint32_t cols, uint32_t *y, uint64_t count,
                       uint32_t rgb) {
  const uint32_t step = DRAW_BOX + DRAW_GAP;
  uint32_t col = 0;
  for (uint64_t n = 0; n < count; n++) {
    if (col == cols) {
      col = 0;
      *y += step;
    }
    if (*y > s->height || s->height - *y < DRAW_BOX + DRAW_MARGIN)
      return;
    fill_rect(s, DRAW_MARGIN + col * step, *y, DRAW_BOX, DRAW_BOX, rgb);
    col++;
  }
  if (count > 0)
    *y += step;
}

enum minimal_draw_result minimal_draw(const struct uefi_loader_info *info) {
  if (info == 0)
    return DRAW_NO_INFO;
  if (info->magic != UEFI_LOADER_MAGIC)
    return DRAW_BAD_MAGIC;
  if (info->version != UEFI_LOADER_VERSION)
    return DRAW_BAD_VERSION;
  if (info->size < HEADER_SIZE)
    return DRAW_BAD_SIZE;

  /* The screen. Needs the fields up to fb_format (fb_base, fb_size, fb_width, fb_height, fb_pitch) */
  if (!HAS(info, fb_format) || info->fb_base == 0)
    return DRAW_NO_FB;
  if (info->fb_format != UEFI_LOADER_FB_RGBX && info->fb_format != UEFI_LOADER_FB_BGRX)
    return DRAW_BAD_FORMAT;
  if (info->fb_width == 0 || info->fb_height == 0 ||
      info->fb_pitch % 4 != 0 || /* rows would not start on a pixel boundary */
      (uint64_t)info->fb_pitch < (uint64_t)info->fb_width * 4 ||
      info->fb_size < (uint64_t)info->fb_pitch * info->fb_height)
    return DRAW_BAD_GEOMETRY;

  struct screen s = {
      .base = (volatile uint8_t *)(uintptr_t)info->fb_base,
      .width = info->fb_width,
      .height = info->fb_height,
      .pitch = info->fb_pitch,
      .format = info->fb_format,
  };
  fill_rect(&s, 0, 0, s.width, s.height, DRAW_COLOR_BG);

  /*
   * How many squares fit in a row. The rightmost column (DRAW_BOX + DRAW_GAP) is kept free for
   * the acpi_rsdp square. If the screen is too narrow for even one, draw none
   */
  const uint32_t step = DRAW_BOX + DRAW_GAP;
  uint32_t cols = 0;
  if (s.width > 2 * DRAW_MARGIN + step)
    cols = (s.width - 2 * DRAW_MARGIN - step + DRAW_GAP) / step;

  uint32_t y = DRAW_MARGIN;
  if (cols > 0) {
    /* The number of memory map entries. Entries are mmap_desc_size apart (part of the contract) */
    if (HAS(info, mmap_desc_size) && info->mmap_desc_size != 0)
      draw_boxes(&s, cols, &y, info->mmap_size / info->mmap_desc_size, DRAW_COLOR_MMAP);
    /* Leave one empty row between the groups */
    y += step;
    if (HAS(info, module_entry_size))
      draw_boxes(&s, cols, &y, info->module_count, DRAW_COLOR_MODULE);
  }

  if (HAS(info, acpi_rsdp) && s.width >= DRAW_MARGIN + DRAW_BOX)
    fill_rect(&s, s.width - DRAW_MARGIN - DRAW_BOX, DRAW_MARGIN, DRAW_BOX, DRAW_BOX,
              info->acpi_rsdp != 0 ? DRAW_COLOR_RSDP : DRAW_COLOR_NO_RSDP);
  return DRAW_OK;
}
