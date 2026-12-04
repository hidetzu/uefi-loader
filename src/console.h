/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * The loader's output. The same text goes to three places:
 *   screen (GOP)  drawn by screen.c, after console_attach_screen
 *   serial        UEFI ConOut (StdErr once drawing on the screen starts)
 *   buffer        added to \uefi-loader.log on the USB stick on failure
 */
#pragma once

#include "efi.h"

/* Make ConOut usable for output. Call first */
void console_init(EFI_SYSTEM_TABLE *st);

/*
 * Start drawing on the screen (frame buffer at fb, width x height pixels, stride pixels per
 * line; with bgr, byte 0 is blue). Fills the screen and places text from the top left.
 * Returns 1 on success. After that, the serial output switches to StdErr.
 */
int console_attach_screen(UINT64 fb, UINT32 width, UINT32 height, UINT32 stride, int bgr);

/* Call after ExitBootServices. ConOut is no longer used */
void console_detach_firmware(void);

/* The format is the one in fmt.h (src/fmt.h) */
void info(const char *fmt, ...);        /* one plain line */
void ok(const char *fmt, ...);          /* "[ OK ] ..." */
void fail(const char *fmt, ...);        /* "[FAIL] ..." */

/* Everything printed so far (ASCII) and its length */
const char *console_log(UINTN *len);
