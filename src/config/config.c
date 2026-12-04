/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Reads the loader's configuration file. The syntax, and what is an error versus
 * a warning, are at the top of config.h (one place only).
 *
 * text may not be NUL-terminated, so every read is compared against end.
 * Values are copied into the arrays of out only after their length is checked.
 */
#include "config.h"

#define PREFIX CONFIG_FILE " line %u: "

/* How much of an unknown key goes into the warning (a longer key is cut and gets ...) */
#define KEY_SHOW 32

static void copy(char *dst, const unsigned char *s, size_t n) {
  for (size_t i = 0; i < n; i++)
    dst[i] = (char)s[i];
  dst[n] = 0;
}

static void copy_str(char *dst, const char *s) {
  while ((*dst++ = *s++))
    ;
}

static int is_space(unsigned char c) { return c == ' ' || c == '\t'; }

/* Whether [s, s + n) equals word */
static int same(const unsigned char *s, size_t n, const char *word) {
  size_t i = 0;
  for (; i < n; i++)
    if (word[i] == 0 || (unsigned char)word[i] != s[i])
      return 0;
  return word[i] == 0;
}

void config_default(struct config *out) {
  copy_str(out->kernel, CONFIG_DEFAULT_KERNEL);
  out->kernel_line = 0;
  out->module_count = 0;
  out->cmdline[0] = 0;
  out->cmdline_line = 0;
}

/*
 * Checks the value of kernel= or module= (a file name) and copies it to dst.
 * Returns 1 on success. The rules are at the top of config.h: starts with \,
 * no /, ASCII only, does not end with \
 */
static int set_path(char *dst, const unsigned char *v, size_t n, unsigned line,
                    const char *key, const struct config_ops *ops) {
  if (n == 0) {
    ops->fail(PREFIX "%s= has no file name", line, key);
    return 0;
  }
  if (n > CONFIG_PATH_MAX) {
    ops->fail(PREFIX "%s= is longer than %u bytes", line, key,
              (unsigned)CONFIG_PATH_MAX);
    return 0;
  }
  if (v[0] != '\\') {
    ops->fail(PREFIX "%s= must start with '\\' (the root of the ESP)", line,
              key);
    return 0;
  }
  for (size_t i = 0; i < n; i++) {
    if (v[i] == '/') {
      ops->fail(PREFIX "%s= uses '/'; separate directories with '\\'", line,
                key);
      return 0;
    }
    if (v[i] >= 0x80) {
      ops->fail(PREFIX "%s= has a non-ASCII byte %#x", line, key,
                (unsigned)v[i]);
      return 0;
    }
  }
  if (v[n - 1] == '\\') {
    ops->fail(PREFIX "%s= ends with '\\' (names a directory, not a file)", line,
              key);
    return 0;
  }
  copy(dst, v, n);
  return 1;
}

/* Turns an unknown key into a one-line warning. Invisible and non-ASCII bytes become ? */
static void warn_key(const unsigned char *k, size_t n, unsigned line,
                     const struct config_ops *ops) {
  char show[KEY_SHOW + 4];
  size_t m = n < KEY_SHOW ? n : KEY_SHOW;
  for (size_t i = 0; i < m; i++)
    show[i] = (k[i] > 0x20 && k[i] < 0x7f) ? (char)k[i] : '?';
  if (m < n) {
    show[m++] = '.';
    show[m++] = '.';
    show[m++] = '.';
  }
  show[m] = 0;
  ops->warn(PREFIX "unknown key \"%s\", skipped", line, show);
}

/* Parses one line (without the line terminator). Returns 1 on success */
static int parse_line(const unsigned char *s, const unsigned char *e,
                      unsigned line, struct config *out,
                      const struct config_ops *ops) {
  /* NUL and control characters are errors anywhere (even in a comment, to catch a broken file early) */
  for (const unsigned char *q = s; q < e; q++) {
    if (*q == 0) {
      ops->fail(PREFIX "NUL byte", line);
      return 0;
    }
    if ((*q < 0x20 && *q != '\t') || *q == 0x7f) {
      ops->fail(PREFIX "control character %#x", line, (unsigned)*q);
      return 0;
    }
  }

  while (s < e && is_space(*s))
    s++;
  while (e > s && is_space(e[-1]))
    e--;
  if (s == e || *s == '#')
    return 1;

  const unsigned char *eq = s;
  while (eq < e && *eq != '=')
    eq++;
  if (eq == e) {
    ops->fail(PREFIX "no '=' (write key=value)", line);
    return 0;
  }
  const unsigned char *ke = eq;
  while (ke > s && is_space(ke[-1]))
    ke--;
  const unsigned char *v = eq + 1;
  while (v < e && is_space(*v))
    v++;
  size_t kn = (size_t)(ke - s), vn = (size_t)(e - v);
  if (kn == 0) {
    ops->fail(PREFIX "no key before '='", line);
    return 0;
  }

  if (same(s, kn, "kernel")) {
    if (out->kernel_line) {
      ops->fail(PREFIX "kernel= is given twice (first on line %u)", line,
                out->kernel_line);
      return 0;
    }
    if (!set_path(out->kernel, v, vn, line, "kernel", ops))
      return 0;
    out->kernel_line = line;
  } else if (same(s, kn, "module")) {
    if (out->module_count == CONFIG_MODULE_MAX) {
      ops->fail(PREFIX "more than %u module= lines", line,
                (unsigned)CONFIG_MODULE_MAX);
      return 0;
    }
    if (!set_path(out->module[out->module_count], v, vn, line, "module", ops))
      return 0;
    out->module_line[out->module_count++] = line;
  } else if (same(s, kn, "cmdline")) {
    if (out->cmdline_line) {
      ops->fail(PREFIX "cmdline= is given twice (first on line %u)", line,
                out->cmdline_line);
      return 0;
    }
    if (vn > CONFIG_CMDLINE_MAX) {
      ops->fail(PREFIX "cmdline= is longer than %u bytes", line,
                (unsigned)CONFIG_CMDLINE_MAX);
      return 0;
    }
    copy(out->cmdline, v, vn);
    out->cmdline_line = line;
  } else {
    warn_key(s, kn, line, ops);
  }
  return 1;
}

int config_parse(const char *text, size_t len, struct config *out,
                 const struct config_ops *ops) {
  const unsigned char *p = (const unsigned char *)text, *end = p + len;

  config_default(out);
  if (len >= 3 && p[0] == 0xef && p[1] == 0xbb && p[2] == 0xbf)
    p += 3;

  /* Lines end with LF; one CR before it is dropped (CRLF). The last line need not end with a newline */
  for (unsigned line = 1; p < end; line++) {
    const unsigned char *s = p, *e = p;
    while (e < end && *e != '\n')
      e++;
    p = e < end ? e + 1 : e;
    if (e > s && e[-1] == '\r')
      e--;
    if (!parse_line(s, e, line, out, ops))
      return 0;
  }
  return 1;
}
