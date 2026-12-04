/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Tests config_parse on the host (Linux). Run make test-config in uefi-loader/.
 *
 * Passes each entry of the table below (configuration file contents) through
 * config_parse, and checks the result (kernel, module list, cmdline), or the refusal
 * reason and line number, against what is expected. The contents are copied into a
 * malloc block of exactly the right size (not NUL-terminated); reading even one byte
 * outside stops ASan. The limit tests build input exactly at the limit (accepted)
 * and one over it (refused).
 *
 *   loader-config-test          run all the tests above
 *   loader-config-test FILE     pass a real configuration file to config_parse and print the result
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"

static char last_fail[512];
static char last_warn[512];
static int nfail, nwarn;

static void t_fail(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(last_fail, sizeof(last_fail), fmt, ap);
  va_end(ap);
  nfail++;
}

static void t_warn(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(last_warn, sizeof(last_warn), fmt, ap);
  va_end(ap);
  nwarn++;
}

static const struct config_ops ops = {t_warn, t_fail};

struct t_case {
  const char *name;
  const char *text;
  size_t len;         /* 0 means strlen(text). Give the length for contents with NUL */
  const char *fail;   /* string expected in the refusal reason (include the line number). NULL means accepted */
  const char *warn;   /* string expected in the warning. NULL means no warning */
  const char *kernel; /* kernel when accepted */
  int nmod;
  const char *mod[3];
  const char *cmdline;
};

#define K "\\kernel.elf"
/* accepted (no warning), accepted (with warning), refused */
#define OK(name, text, kernel, nmod, mods, cmdline) \
  {name, text, 0, NULL, NULL, kernel, nmod, mods, cmdline}
#define WARN(name, text, warn, kernel, cmdline) \
  {name, text, 0, NULL, warn, kernel, 0, {0}, cmdline}
#define BAD(name, text, len, fail, warn) \
  {name, text, len, fail, warn, NULL, 0, {0}, NULL}
#define M(...) {__VA_ARGS__}

static const struct t_case cases[] = {
    /* Accepted */
    OK("empty", "", K, 0, M(0), ""),
    OK("comments", "# a\n\n   # indented\n\t\n", K, 0, M(0), ""),
    OK("basic",
       "# kernel and modules\nkernel=\\boot\\my.elf\nmodule=\\disk.img\nmodule=\\b.img\n"
       "cmdline=test=hello x=1\n",
       "\\boot\\my.elf", 2, M("\\disk.img", "\\b.img"), "test=hello x=1"),
    OK("crlf", "kernel=\\k.elf\r\nmodule=\\m\r\ncmdline=a b\r\n", "\\k.elf", 1,
       M("\\m"), "a b"),
    OK("no-last-newline", "module=\\m\ncmdline=last", K, 1, M("\\m"), "last"),
    OK("crlf-no-last-newline", "cmdline=last\r", K, 0, M(0), "last"),
    OK("spaces", "  kernel \t=  \\k.elf \t\r\n cmdline =  a  b  \n", "\\k.elf",
       0, M(0), "a  b"),
    OK("bom", "\xef\xbb\xbfkernel=\\k.elf\n", "\\k.elf", 0, M(0), ""),
    OK("empty-cmdline", "cmdline=\n", K, 0, M(0), ""),
    OK("hash-in-value", "cmdline=a#b # c\n", K, 0, M(0), "a#b # c"),
    OK("equals-in-value", "cmdline=root=x=y\n", K, 0, M(0), "root=x=y"),
    OK("utf8-cmdline", "cmdline=\xe3\x81\x82\n", K, 0, M(0), "\xe3\x81\x82"),
    OK("tab-in-cmdline", "cmdline=a\tb\n", K, 0, M(0), "a\tb"),
    OK("space-in-path", "module=\\my disk.img\n", K, 1, M("\\my disk.img"), ""),
    OK("no-kernel-line", "module=\\m\n", K, 1, M("\\m"), ""),
    OK("utf8-comment", "# \xe3\x81\x82\nkernel=\\k\n", "\\k", 0, M(0), ""),

    /* Skipped with a warning */
    WARN("unknown-key", "foo=bar\nkernel=\\k\n",
         "line 1: unknown key \"foo\", skipped", "\\k", ""),
    WARN("upper-key", "cmdline=a\nKernel=\\k\n", "line 2: unknown key \"Kernel\"",
         K, "a"),
    WARN("long-unknown-key", "abcdefghijklmnopqrstuvwxyz0123456789=1\n",
         "unknown key \"abcdefghijklmnopqrstuvwxyz012345...\"", K, ""),
    /* A BOM not at the start is just bytes (it becomes part of the key) */
    WARN("bom-not-at-head", "\n\xef\xbb\xbfkernel=\\k\n",
         "line 2: unknown key \"???kernel\"", K, ""),

    /* Errors (parsing stops) */
    BAD("no-equals", "kernel=\\k\n\nkernel\n", 0, "line 3: no '='", NULL),
    BAD("no-key", "=\\k\n", 0, "line 1: no key", NULL),
    BAD("kernel-twice", "kernel=\\a\n# x\nkernel=\\b\n", 0,
        "line 3: kernel= is given twice (first on line 1)", NULL),
    BAD("cmdline-twice", "cmdline=a\ncmdline=a\n", 0,
        "line 2: cmdline= is given twice (first on line 1)", NULL),
    BAD("empty-kernel", "kernel=  \n", 0, "line 1: kernel= has no file name",
        NULL),
    BAD("empty-module", "module=\n", 0, "line 1: module= has no file name",
        NULL),
    BAD("relative-path", "kernel=kernel.elf\n", 0,
        "line 1: kernel= must start with '\\'", NULL),
    BAD("slash", "module=\\boot/disk.img\n", 0, "line 1: module= uses '/'",
        NULL),
    BAD("slash-head", "kernel=/kernel.elf\n", 0,
        "line 1: kernel= must start with '\\'", NULL),
    BAD("dir", "module=\\boot\\\n", 0, "line 1: module= ends with '\\'", NULL),
    BAD("utf8-path", "kernel=\\\xe3\x81\x82.elf\n", 0,
        "line 1: kernel= has a non-ASCII byte 0xe3", NULL),
    BAD("nul", "kernel=\\k\0.elf\n", 15, "line 1: NUL byte", NULL),
    BAD("nul-in-comment", "# a\0b\n", 6, "line 1: NUL byte", NULL),
    BAD("cr-in-middle", "cmdline=a\rb\n", 0, "line 1: control character 0xd",
        NULL),
    BAD("bare-cr-lines", "kernel=\\a\rkernel=\\b\n", 0,
        "line 1: control character 0xd", NULL),
    BAD("del", "cmdline=a\x7f\n", 0, "line 1: control character 0x7f", NULL),
    /* A warning, then an error that stops parsing */
    BAD("warn-then-fail", "x=1\nmodule=\n", 0,
        "line 2: module= has no file name", "line 1: unknown key"),
};
#define NCASES (sizeof(cases) / sizeof(cases[0]))

static int failed;

static void check(int cond, const char *name, const char *what) {
  if (!cond) {
    printf("FAIL %s: %s\n", name, what);
    failed++;
  }
}

/* Copies text (len bytes) into a block of exactly that size and parses it */
static int parse(const char *text, size_t len, struct config *c) {
  char *buf = malloc(len ? len : 1);
  memcpy(buf, text, len);
  last_fail[0] = last_warn[0] = 0;
  nfail = nwarn = 0;
  memset(c, 0x5a, sizeof(*c));
  int r = config_parse(buf, len, c, &ops);
  free(buf);
  return r;
}

static void report(const char *name, int before, int r) {
  printf("%s %-22s %s\n", failed == before ? "ok  " : "FAIL", name,
         r ? (nwarn ? last_warn : "parsed") : last_fail);
}

static void run(const struct t_case *t) {
  struct config c;
  size_t len = t->len ? t->len : strlen(t->text);
  int before = failed;
  int r = parse(t->text, len, &c);

  if (t->fail == NULL) {
    check(r == 1, t->name, last_fail);
    check(nfail == 0, t->name, "fail was called");
    if (r) {
      check(strcmp(c.kernel, t->kernel) == 0, t->name, "kernel");
      check((int)c.module_count == t->nmod, t->name, "module_count");
      for (int i = 0; i < t->nmod && i < (int)c.module_count; i++)
        check(strcmp(c.module[i], t->mod[i]) == 0, t->name, "module");
      check(strcmp(c.cmdline, t->cmdline) == 0, t->name, "cmdline");
    }
  } else {
    check(r == 0, t->name, "was accepted");
    check(nfail == 1, t->name, "fail was not called once");
    check(strstr(last_fail, t->fail) != NULL, t->name, "reason");
    check(strncmp(last_fail, "\\uefi-loader.conf line ", 23) == 0, t->name,
          "reason does not start with the file and line");
  }
  if (t->warn)
    check(nwarn == 1 && strstr(last_warn, t->warn) != NULL, t->name, "warning");
  else
    check(nwarn == 0, t->name, "unexpected warning");
  report(t->name, before, r);
}

/* Limit tests. Exactly at the limit is accepted, one over is refused */
static void run_limits(void) {
  static char text[64 * 1024];
  struct config c;
  int before, r;
  char want[128];

  /* Path length: \ plus (limit - 1) a's (the over case adds one more a) */
  for (int over = 0; over <= 1; over++) {
    int n = CONFIG_PATH_MAX + over;
    int k = snprintf(text, sizeof(text), "kernel=\\");
    memset(text + k, 'a', n - 1);
    k += n - 1;
    text[k++] = '\n';
    before = failed;
    r = parse(text, k, &c);
    const char *name = over ? "path-over" : "path-max";
    if (!over) {
      check(r == 1 && strlen(c.kernel) == CONFIG_PATH_MAX, name, last_fail);
    } else {
      snprintf(want, sizeof(want), "line 1: kernel= is longer than %u bytes",
               CONFIG_PATH_MAX);
      check(r == 0 && strstr(last_fail, want) != NULL, name, "reason");
    }
    report(name, before, r);
  }

  /* Number of module= lines */
  for (int over = 0; over <= 1; over++) {
    int n = CONFIG_MODULE_MAX + over, k = 0;
    for (int i = 0; i < n; i++)
      k += snprintf(text + k, sizeof(text) - k, "module=\\m%d\n", i);
    before = failed;
    r = parse(text, k, &c);
    const char *name = over ? "modules-over" : "modules-max";
    if (!over) {
      check(r == 1 && c.module_count == CONFIG_MODULE_MAX, name, last_fail);
      check(r == 1 && strcmp(c.module[CONFIG_MODULE_MAX - 1], "\\m15") == 0 &&
                c.module_line[CONFIG_MODULE_MAX - 1] == CONFIG_MODULE_MAX,
            name, "last module");
    } else {
      snprintf(want, sizeof(want), "line %u: more than %u module= lines",
               CONFIG_MODULE_MAX + 1, CONFIG_MODULE_MAX);
      check(r == 0 && strstr(last_fail, want) != NULL, name, "reason");
    }
    report(name, before, r);
  }

  /* cmdline length (no newline on the last line) */
  for (int over = 0; over <= 1; over++) {
    int n = CONFIG_CMDLINE_MAX + over;
    int k = snprintf(text, sizeof(text), "# c\ncmdline=");
    memset(text + k, 'x', n);
    k += n;
    before = failed;
    r = parse(text, k, &c);
    const char *name = over ? "cmdline-over" : "cmdline-max";
    if (!over) {
      check(r == 1 && strlen(c.cmdline) == CONFIG_CMDLINE_MAX &&
                c.cmdline_line == 2,
            name, last_fail);
    } else {
      snprintf(want, sizeof(want), "line 2: cmdline= is longer than %u bytes",
               CONFIG_CMDLINE_MAX);
      check(r == 0 && strstr(last_fail, want) != NULL, name, "reason");
    }
    report(name, before, r);
  }

  /* A long comment line is accepted (there is no limit on line length) */
  {
    int k = 0;
    text[k++] = '#';
    memset(text + k, 'c', 40000);
    k += 40000;
    k += snprintf(text + k, sizeof(text) - k, "\nkernel=\\k\n");
    before = failed;
    r = parse(text, k, &c);
    check(r == 1 && strcmp(c.kernel, "\\k") == 0 && c.kernel_line == 2,
          "long-comment", last_fail);
    report("long-comment", before, r);
  }

  /* config_default: when there is no configuration file */
  {
    before = failed;
    memset(&c, 0x5a, sizeof(c));
    config_default(&c);
    check(strcmp(c.kernel, "\\kernel.elf") == 0 && c.kernel_line == 0 &&
              c.module_count == 0 && c.cmdline[0] == 0 && c.cmdline_line == 0,
          "default", "config_default");
    report("default", before, 1);
  }
}

/* Parses a real configuration file and prints the result */
static int check_file(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) {
    perror(path);
    return 1;
  }
  static char buf[1024 * 1024];
  size_t n = fread(buf, 1, sizeof(buf), f);
  fclose(f);
  struct config c;
  int r = parse(buf, n, &c);
  if (nwarn)
    printf("warning (last of %d): %s\n", nwarn, last_warn);
  if (!r) {
    printf("%s: refused: %s\n", path, last_fail);
    return 1;
  }
  printf("kernel  %s%s\n", c.kernel, c.kernel_line ? "" : " (default)");
  for (unsigned i = 0; i < c.module_count; i++)
    printf("module  %s (line %u)\n", c.module[i], c.module_line[i]);
  printf("cmdline \"%s\"\n", c.cmdline);
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 1)
    return check_file(argv[1]);
  for (unsigned i = 0; i < NCASES; i++)
    run(&cases[i]);
  run_limits();
  if (failed) {
    printf("test-config: %d FAILED\n", failed);
    return 1;
  }
  printf("all ok (%u cases)\n", (unsigned)NCASES + 8);
  return 0;
}
