/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Formatted strings. The conversions are listed in fmt.h.
 */
#include "fmt.h"

#include <stdint.h>

struct out {
  char *buf;
  size_t size; /* size of buf. The last byte is kept for \0 */
  size_t len;  /* number of characters produced */
};

static void put(struct out *o, char c) {
  if (o->len + 1 < o->size)
    o->buf[o->len] = c;
  o->len++;
}

/* Flags and width (what comes between % and the conversion character) */
struct spec {
  int width;  /* pad if shorter than this */
  int left;   /* '-': left-justify (pad on the right with spaces) */
  char pad;   /* character to pad on the left when right-justifying (' ' or '0') */
  int prefix; /* '#': prefix hexadecimal with 0x */
};

/* Write n characters of s, padded to the width */
static void put_str(struct out *o, const char *s, int n,
                    const struct spec *sp) {
  int fill = sp->width > n ? sp->width - n : 0;

  if (!sp->left)
    while (fill-- > 0)
      put(o, ' ');
  for (int i = 0; i < n; i++)
    put(o, s[i]);
  if (sp->left)
    while (fill-- > 0)
      put(o, ' ');
}

/* Write n in base base */
static void put_num(struct out *o, uint64_t n, int base,
                    const struct spec *sp) {
  char tmp[24];
  int i = 0;

  do {
    tmp[i++] = "0123456789abcdef"[n % base];
    n /= base;
  } while (n != 0);

  int len = i + (sp->prefix ? 2 : 0);
  int fill = sp->width > len ? sp->width - len : 0;
  if (!sp->left && sp->pad == ' ')
    while (fill-- > 0)
      put(o, ' ');
  if (sp->prefix) {
    put(o, '0');
    put(o, 'x');
  }
  if (!sp->left && sp->pad == '0')
    while (fill-- > 0)
      put(o, '0');
  while (i > 0)
    put(o, tmp[--i]);
  if (sp->left)
    while (fill-- > 0)
      put(o, ' ');
}

size_t vformat(char *buf, size_t size, const char *fmt, va_list ap) {
  struct out o = {buf, size, 0};

  for (; *fmt; fmt++) {
    if (*fmt != '%') {
      put(&o, *fmt);
      continue;
    }
    fmt++;
    struct spec sp = {0, 0, ' ', 0};
    int is_long = 0;
    for (;; fmt++) {
      if (*fmt == '-')
        sp.left = 1;
      else if (*fmt == '#')
        sp.prefix = 1;
      else if (*fmt == '0')
        sp.pad = '0';
      else
        break;
    }
    while (*fmt >= '0' && *fmt <= '9')
      sp.width = sp.width * 10 + (*fmt++ - '0');
    if (*fmt == 'l') {
      is_long = 1;
      fmt++;
    }

    switch (*fmt) {
    case 's': {
      const char *s = va_arg(ap, const char *);
      int n = 0;
      if (!s)
        s = "(null)";
      while (s[n])
        n++;
      put_str(&o, s, n, &sp);
      break;
    }
    case 'u':
      sp.prefix = 0;
      put_num(&o, is_long ? va_arg(ap, uint64_t) : va_arg(ap, unsigned int),
              10, &sp);
      break;
    case 'x':
      put_num(&o, is_long ? va_arg(ap, uint64_t) : va_arg(ap, unsigned int),
              16, &sp);
      break;
    case '%':
      put(&o, '%');
      break;
    case '\0':
      fmt--; /* the format ended with %. The loop's fmt++ brings it back to the end */
      break;
    default: /* unknown conversions are printed as they are */
      put(&o, '%');
      put(&o, *fmt);
      break;
    }
  }

  if (size > 0)
    buf[o.len < size ? o.len : size - 1] = '\0';
  return o.len;
}
