/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * The loader's output. See console.h.
 */
#include "console.h"

#include <stdarg.h>

#include "fmt.h"
#include "screen.h"

static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *serial; /* 0: no output */
static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *stderr_out;
static struct screen screen;
static int has_screen;

static char logbuf[8192];
static UINTN loglen;

void console_init(EFI_SYSTEM_TABLE *st) {
  serial = st->ConOut;
  stderr_out = st->StdErr;
}

/* Print an ASCII string to the serial console as UTF-16. \n becomes \r\n */
static void serial_puts(const char *s) {
  CHAR16 w[64];
  int n = 0;

  if (!serial)
    return;
  for (; *s; s++) {
    if (*s == '\n')
      w[n++] = L'\r';
    w[n++] = (CHAR16)(unsigned char)*s;
    if (n >= 62) {
      w[n] = 0;
      serial->OutputString(serial, w);
      n = 0;
    }
  }
  w[n] = 0;
  serial->OutputString(serial, w);
}

/* Send one string to all three outputs. On the screen, draw it in color */
static void emit(enum screen_color color, const char *s) {
  for (const char *p = s; *p && loglen < sizeof(logbuf); p++)
    logbuf[loglen++] = *p;
  serial_puts(s);
  if (has_screen) {
    screen_set_color(&screen, color);
    screen_puts(&screen, s);
  }
}

/* Format one line and print it. The trailing \n is added here */
static void emit_line(enum screen_color color, const char *fmt, va_list ap) {
  char line[256];

  vformat(line, sizeof(line), fmt, ap);
  emit(color, line);
  emit(color, "\n");
}

void info(const char *fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  emit_line(SCREEN_TEXT, fmt, ap);
  va_end(ap);
}

void ok(const char *fmt, ...) {
  va_list ap;

  emit(SCREEN_TEXT, "[");
  emit(SCREEN_OK, " OK ");
  emit(SCREEN_TEXT, "] ");
  va_start(ap, fmt);
  emit_line(SCREEN_TEXT, fmt, ap);
  va_end(ap);
}

void fail(const char *fmt, ...) {
  va_list ap;

  emit(SCREEN_TEXT, "[");
  emit(SCREEN_FAIL, "FAIL");
  emit(SCREEN_TEXT, "] ");
  va_start(ap, fmt);
  emit_line(SCREEN_TEXT, fmt, ap);
  va_end(ap);
}

int console_attach_screen(UINT64 fb, UINT32 width, UINT32 height, UINT32 stride, int bgr) {
  if (!screen_init(&screen, (volatile uint32_t *)fb, width, height, stride, bgr))
    return 0;
  has_screen = 1;

  /*
   * From here on, switch the serial output to StdErr. OVMF's ConOut also draws
   * on the GOP screen, so it overlaps our own text and its scrolling shifts the
   * screen (observed on QEMU). OVMF's StdErr goes to the serial port only.
   */
  if (stderr_out)
    serial = stderr_out;
  return 1;
}

void console_detach_firmware(void) { serial = 0; }

const char *console_log(UINTN *len) {
  *len = loglen;
  return logbuf;
}
