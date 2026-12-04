/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Read and write files on the device the loader itself was loaded from (the FAT on a USB stick).
 */
#pragma once

#include "efi.h"

/*
 * Read the whole file name on device into memory from AllocatePool.
 * On success, fill in *buf and *size and return 1. On failure, print the reason with fail().
 */
int read_file(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name,
              void **buf, UINTN *size);

/*
 * Same as read_file, but the memory comes from AllocatePages(AllocateAnyPages,
 * EfiLoaderData). The contents start 4 KiB-aligned. The firmware chooses the address (for modules)
 */
int read_file_pages(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name,
                    void **buf, UINTN *size);

/*
 * Read up to max bytes of name on device into buf (small settings such as \uefi-loader.conf).
 * Returns the number of bytes read. -1 if the file does not exist (Open returns EFI_NOT_FOUND),
 * -2 if it cannot be opened or read for another reason (neither prints with fail(): the file is
 * optional, so the caller decides what to do)
 */
int read_small_file(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name, void *buf,
                    UINTN max);

/*
 * Add len bytes of buf at the end of name on device, creating the file if it does not exist.
 * An existing file is never deleted or shortened. Returns 1 on success
 */
int append_file(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name,
                const void *buf, UINTN len);
