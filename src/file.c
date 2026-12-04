/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Read and write files. See file.h.
 */
#include "file.h"

#include "console.h"

/* Convert a UEFI file name (UTF-16) to ASCII for messages */
static const char *ascii_name(const CHAR16 *name) {
  static char buf[256]; /* up to the config file path limit (CONFIG_PATH_MAX in config.h) */
  UINTN i = 0;

  for (; name[i] && i + 1 < sizeof(buf); i++)
    buf[i] = name[i] < 0x80 ? (char)name[i] : '?';
  buf[i] = '\0';
  return buf;
}

/* Open the root directory (\) of device. Returns 1 on success */
static int open_root(EFI_BOOT_SERVICES *bs, EFI_HANDLE device,
                     EFI_FILE_PROTOCOL **root) {
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs;

  if (bs->HandleProtocol(device, &simple_fs_guid, (void **)&fs) !=
      EFI_SUCCESS)
    return 0;
  return fs->OpenVolume(fs, root) == EFI_SUCCESS;
}

/* Get memory for size bytes. With pages, from AllocatePages (4 KiB-aligned); otherwise from AllocatePool */
static int get_memory(EFI_BOOT_SERVICES *bs, UINT64 size, int pages, void **buf) {
  if (!pages)
    return bs->AllocatePool(EfiLoaderData, size, buf) == EFI_SUCCESS;
  /* One page even for an empty file (so the address is not 0) */
  UINTN n = size ? (size + 4095) / 4096 : 1;
  EFI_PHYSICAL_ADDRESS a = 0;
  if (bs->AllocatePages(AllocateAnyPages, EfiLoaderData, n, &a) != EFI_SUCCESS)
    return 0;
  *buf = (void *)a;
  return 1;
}

static int read_whole(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name,
                      void **buf, UINTN *size, int pages) {
  EFI_FILE_PROTOCOL *root;
  EFI_FILE_PROTOCOL *file;
  UINT64 end;
  int done = 0;

  if (!open_root(bs, device, &root)) {
    fail("%s: no file system on the boot device", ascii_name(name));
    return 0;
  }
  if (root->Open(root, &file, name, EFI_FILE_MODE_READ, 0) != EFI_SUCCESS) {
    fail("%s: not found", ascii_name(name));
    root->Close(root);
    return 0;
  }

  /* Get the size by moving the position to the end of the file and reading it back */
  if (file->SetPosition(file, 0xffffffffffffffffULL) != EFI_SUCCESS ||
      file->GetPosition(file, &end) != EFI_SUCCESS ||
      file->SetPosition(file, 0) != EFI_SUCCESS) {
    fail("%s: cannot get the size", ascii_name(name));
  } else if (!get_memory(bs, end, pages, buf)) {
    fail("%s: out of memory (%lu bytes)", ascii_name(name), end);
  } else {
    *size = end;
    if (file->Read(file, size, *buf) == EFI_SUCCESS && *size == end)
      done = 1;
    else
      fail("%s: read error", ascii_name(name));
  }
  file->Close(file);
  root->Close(root);
  return done;
}

int read_file(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name,
              void **buf, UINTN *size) {
  return read_whole(bs, device, name, buf, size, 0);
}

int read_file_pages(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name,
                    void **buf, UINTN *size) {
  return read_whole(bs, device, name, buf, size, 1);
}

int read_small_file(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name, void *buf,
                    UINTN max) {
  EFI_FILE_PROTOCOL *root;
  EFI_FILE_PROTOCOL *file;
  if (!open_root(bs, device, &root))
    return -2;
  EFI_STATUS s = root->Open(root, &file, name, EFI_FILE_MODE_READ, 0);
  if (s != EFI_SUCCESS) {
    root->Close(root);
    return s == EFI_NOT_FOUND ? -1 : -2;
  }
  UINTN size = max;
  int n = file->Read(file, &size, buf) == EFI_SUCCESS ? (int)size : -2;
  file->Close(file);
  root->Close(root);
  return n;
}

int append_file(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, CHAR16 *name,
                const void *buf, UINTN len) {
  UINT64 mode = EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE;
  EFI_FILE_PROTOCOL *root;
  EFI_FILE_PROTOCOL *file;
  UINTN size = len;
  int done = 0;

  if (!open_root(bs, device, &root))
    return 0;
  /*
   * CREATE means "create if missing": an existing file is opened as it is. Never
   * Delete it: the file may hold earlier runs (or be someone else's), and a Delete
   * followed by a failed create would lose it. Write after its end instead, so the
   * old contents stay as they were. A read-only file cannot be opened for writing,
   * and then nothing is written.
   */
  if (root->Open(root, &file, name, mode, 0) != EFI_SUCCESS) {
    root->Close(root);
    return 0;
  }
  if (file->SetPosition(file, 0xffffffffffffffffULL) == EFI_SUCCESS)
    done = file->Write(file, &size, (void *)buf) == EFI_SUCCESS && size == len;
  /* Close makes the written data reach the disk */
  file->Close(file);
  root->Close(root);
  return done;
}
