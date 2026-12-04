/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * The body of the example kernel. Called by entry.S after it has switched to its own stack.
 * Reads the handoff structure, draws on the screen (draw.c), and stops with hlt.
 *
 * It prints no text (it has no font). When it cannot draw (wrong magic, no screen,
 * and so on), it stops without drawing anything. An unchanged screen is itself the
 * sign that the structure could not be read.
 */
#include "draw.h"

__attribute__((noreturn)) void kernel_main(const struct uefi_loader_info *info) {
  (void)minimal_draw(info);
  for (;;)
    __asm__ volatile("cli; hlt");
}
