/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * config: reads the loader's configuration file (\uefi-loader.conf at the root
 * of the ESP).
 *
 * Does not depend on UEFI. The loader reads the file; this code receives the
 * contents in memory (text, len bytes) and splits them into struct config.
 * Warnings and failure reasons are printed through functions the caller passes
 * in struct config_ops (the same shape as struct elf_load_ops in ../elf/).
 * The loader passes info and fail; the host test (uefi-loader/test/config_test.c)
 * passes functions that remember the messages. Only a freestanding C header
 * (stddef.h) is used.
 *
 * Syntax (written in this one place; the README and the specification point here):
 *
 *   # comment
 *   kernel=\kernel.elf
 *   module=\disk.img
 *   module=\initrd.img
 *   cmdline=console=fb test=hello
 *
 *   - One key=value per line. Lines end with LF or CRLF. The last line need not
 *     end with a newline
 *   - Leading and trailing blanks (spaces, tabs) on a line are ignored. Blanks
 *     around = are ignored too
 *   - Empty lines and lines starting with # are skipped. A # inside a value is
 *     part of the value (not a comment)
 *   - A UTF-8 BOM (EF BB BF) at the start of the file is skipped
 *   - Keys are lowercase: kernel, module and cmdline. Any other key prints one
 *     warning line and the line is skipped (an uppercase Kernel= is also skipped
 *     as an unknown key)
 *   - kernel=: the ELF to load. At most once. If absent, \kernel.elf (the same as
 *     when there is no file)
 *   - module=: a file to read into memory as well. 0 to CONFIG_MODULE_MAX times.
 *     Kept in the order written
 *   - cmdline=: the string passed to the kernel. At most once. May be empty.
 *     If absent, empty
 *   - File names (kernel=, module=) are paths from the root of the ESP; they start
 *     with \ and use \ as the separator. / is not accepted. ASCII only. The name
 *     is passed to the kernel exactly as written (uefi_loader.h)
 *
 * Errors (stop reading and return 0; the loader stops with [FAIL]):
 *   a line without =, an empty key, NUL, control characters other than tab
 *   (including DEL, and a CR in the middle of a line), a second kernel= or
 *   cmdline=, an empty value for kernel= or module=, a value that breaks the
 *   name rules, a value over its limit, more than CONFIG_MODULE_MAX module= lines
 * Warnings (skip that line and continue): an unknown key
 * Every message has the form "\uefi-loader.conf line N: ..." and says which line
 * is wrong and why.
 */
#pragma once

#include <stddef.h>

/* The configuration file name (at the root of the ESP), and the kernel read when there is no file */
#define CONFIG_FILE "\\uefi-loader.conf"
#define CONFIG_DEFAULT_KERNEL "\\kernel.elf"

/*
 * Limits (in bytes, not counting the terminating 0). There is no limit on the
 * length of a line itself (lines are parsed in place, not copied, so none is
 * needed; a long line is rejected by the value limits)
 *   CONFIG_PATH_MAX     255: a FAT long name allows 255 characters per name. The
 *                            same number is used for the whole path
 *   CONFIG_MODULE_MAX    16: enough for a disk image, an initrd, fonts and so on
 *   CONFIG_CMDLINE_MAX 1023: 1 KiB with the 0. Enough for a few short key=value pairs
 * struct config is about 5.4 KiB. The loader keeps it static (not on the stack)
 */
#define CONFIG_PATH_MAX 255
#define CONFIG_MODULE_MAX 16
#define CONFIG_CMDLINE_MAX 1023

/*
 * The result. Strings are copied from text and NUL-terminated (text need not be
 * NUL-terminated, and the loader may free text after parsing)
 */
struct config {
  char kernel[CONFIG_PATH_MAX + 1];
  unsigned kernel_line; /* line of kernel=. 0 if absent (\kernel.elf) */
  char module[CONFIG_MODULE_MAX][CONFIG_PATH_MAX + 1];
  unsigned module_line[CONFIG_MODULE_MAX]; /* line of each module= */
  unsigned module_count;
  char cmdline[CONFIG_CMDLINE_MAX + 1];
  unsigned cmdline_line; /* line of cmdline=. 0 if absent (empty) */
};

struct config_ops {
  /* Print one warning line (parsing continues). printf-style format (fmt.h subset: %s %u %x) */
  void (*warn)(const char *fmt, ...);
  /* Print one line with the reason for an error. config_parse then returns 0 */
  void (*fail)(const char *fmt, ...);
};

/* Fill out with the result for a missing file (kernel \kernel.elf, no modules, empty cmdline) */
void config_default(struct config *out);

/*
 * Parse text (len bytes) into out. Returns 1 on success. On error, prints the
 * reason with ops->fail and returns 0 (the contents of out must not be used then).
 * Never reads outside text
 */
int config_parse(const char *text, size_t len, struct config *out,
                 const struct config_ops *ops);
