/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * The main part of uefi-loader.
 *
 * The firmware loads \EFI\BOOT\BOOTX64.EFI (this program) from the ESP (a USB
 * stick, for example) and calls efi_main. The loader then goes through these steps:
 *
 *   1. Find the screen (GOP) and make it ready for text
 *   2. Read \uefi-loader.conf from the same device (config/config.h), read the
 *      kernel named there (\kernel.elf if there is none), and place its ELF PT_LOAD segments
 *   3. Get memory for the handoff structure (include/uefi_loader.h), read the
 *      module= files and copy cmdline=. All of this happens after the kernel is placed
 *   4. Get the memory map and leave the firmware with ExitBootServices
 *   5. Call the kernel entry with the address of the handoff structure in rdi
 *
 * On failure, the loader shows [FAIL] and the reason on the screen, adds
 * everything it printed to the end of \uefi-loader.log (LOG_FILE) on the USB stick,
 * and stops. On success it does not write to the USB stick.
 * Only when built with make LOG=1, it also adds to the log on success, just
 * before ExitBootServices, with a summary of the memory map (to read what
 * happened on real hardware from the host). No other file is written.
 */
#include "build_config.h" /* build/build_config.h. LOG_ALWAYS (written by the Makefile) */
#include "config/config.h"
#include "console.h"
#include "efi.h"
#include "file.h"
#include "elf/elf_load.h"
#include "uefi_loader.h"

/* The log file at the root of the boot device. The loader only ever appends to it */
#define LOG_FILE "\\uefi-loader.log"

/* How much of the console buffer is already in LOG_FILE (so no line is added twice) */
static UINTN log_saved;

/* Add what was printed since the last call to LOG_FILE. Returns 1 on success */
static int save_log(EFI_BOOT_SERVICES *bs, EFI_HANDLE device) {
  UINTN len;
  const char *log = console_log(&len);
  if (!append_file(bs, device, L"" LOG_FILE, log + log_saved, len - log_saved))
    return 0;
  log_saved = len;
  return 1;
}

/*
 * Type of the kernel entry. The kernel is a plain ELF, so it takes its
 * argument by the System V ABI convention (the first one in rdi). This loader
 * is compiled for the MS ABI (the first one in rcx), so sysv_abi switches just
 * this call to the System V convention.
 */
typedef void (__attribute__((sysv_abi)) * kernel_entry_t)(
    const struct uefi_loader_info *info);

/*
 * Everything handed to the kernel (the handoff structure, the module list, the module
 * names, cmdline) in one block. It comes from AllocatePages(EfiLoaderData) and lives
 * outside the loader image ("everything handed over is EfiLoaderData" at the top of
 * uefi_loader.h). About 5.6 KiB, 2 pages.
 * Every address field points inside this block
 */
struct handoff {
  struct uefi_loader_info info;
  struct uefi_loader_module modules[CONFIG_MODULE_MAX];
  char names[CONFIG_MODULE_MAX][CONFIG_PATH_MAX + 1];
  char cmdline[CONFIG_CMDLINE_MAX + 1];
};

/*
 * Size limit of the config file (\uefi-loader.conf). Beyond it: [FAIL]. It holds one
 * short setting per line, so 16 KiB is enough (the buffer is static, not on the stack)
 */
#define CONFIG_FILE_MAX (16 * 1024)

/* Contents of the config file and the parsed result (struct config is about 5.4 KiB) */
static char config_text[CONFIG_FILE_MAX + 1];
static struct config cfg;

/* The screen as read from GOP (filled in by find_screen) */
static struct {
  UINT64 base, size;
  UINT32 width, height, stride; /* stride is pixels per line */
  UINT32 format;                /* UEFI_LOADER_FB_* (same numbers as UEFI) */
} screen;

/* GPT GUID of the boot partition (filled in by find_part_guid; stays 0 if unknown) */
static UINT8 part_guid[16];

static void halt(void) {
  for (;;)
    __asm__ volatile("hlt");
}

/*
 * How to end on failure: add what was printed to LOG_FILE and stop.
 * Reading the USB stick on the host then shows what happened.
 * Call before ExitBootServices (it uses Boot Services).
 */
static void stop(EFI_BOOT_SERVICES *bs, EFI_HANDLE device) {
  /*
   * Stop the 5-minute watchdog armed by the boot manager (UEFI Specification 2.11,
   * 3.1.2 and 7.5.1). Otherwise the [FAIL] screen disappears in a reset after
   * about 5 minutes (301 seconds on QEMU)
   */
  if (bs->SetWatchdogTimer(0, 0, 0, 0) != EFI_SUCCESS)
    info("could not stop the watchdog; the machine may reset in 5 minutes");
  if (device && save_log(bs, device))
    info("wrote %s on the boot device", LOG_FILE);
  info("stopped. hold the power button to turn off.");
  halt();
}

/* Find GOP and fill in screen. Returns 1 on success */
static int find_screen(EFI_BOOT_SERVICES *bs) {
  EFI_GRAPHICS_OUTPUT_PROTOCOL *gop;

  if (bs->LocateProtocol(&gop_guid, 0, (void **)&gop) != EFI_SUCCESS)
    return 0;
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *mi = gop->Mode->Info;
  /* Only formats that can be drawn directly into the frame buffer */
  if (mi->PixelFormat != PixelRedGreenBlueReserved8BitPerColor &&
      mi->PixelFormat != PixelBlueGreenRedReserved8BitPerColor)
    return 0;
  screen.base = gop->Mode->FrameBufferBase;
  screen.size = gop->Mode->FrameBufferSize;
  screen.width = mi->HorizontalResolution;
  screen.height = mi->VerticalResolution;
  screen.stride = mi->PixelsPerScanLine;
  /* UEFI_LOADER_FB_RGBX and BGRX use the same numbers as UEFI (uefi_loader.h) */
  screen.format = mi->PixelFormat == PixelBlueGreenRedReserved8BitPerColor ? UEFI_LOADER_FB_BGRX
                                                                            : UEFI_LOADER_FB_RGBX;
  return 1;
}

/*
 * Get the memory map, call ExitBootServices and jump to the kernel.
 * Returns only if something failed before ExitBootServices was called (Boot
 * Services are still usable). If ExitBootServices itself fails, the firmware
 * may be partly shut down, so neither ConOut nor files are used: print to the
 * screen only and stop.
 *
 * Between GetMemoryMap and ExitBootServices, nothing may change the memory map
 * (AllocatePool, output to ConOut, and so on). A change makes MapKey stale and
 * ExitBootServices fails. On failure, get the map again and try once more.
 * The map fields handed to the kernel (mmap_*) are written after
 * ExitBootServices succeeds, from that round's GetMemoryMap (after a retry, the
 * values of the last round)
 */
static void exit_and_jump(EFI_HANDLE image, EFI_BOOT_SERVICES *bs, UINT64 entry,
                          struct uefi_loader_info *li) {
  UINTN size = 0, key, dsize;
  UINT32 dver;
  void *map = 0;

  /* The first call is for the size. Add room for the entries AllocatePool adds */
  if (bs->GetMemoryMap(&size, map, &key, &dsize, &dver) !=
      EFI_BUFFER_TOO_SMALL) {
    fail("GetMemoryMap");
    return;
  }
  size += 8 * dsize;
  if (bs->AllocatePool(EfiLoaderData, size, &map) != EFI_SUCCESS) {
    fail("out of memory for the memory map");
    return;
  }
  UINTN cap = size;

  /* From here to ExitBootServices, print nothing */
  for (int tries = 0; tries < 2; tries++) {
    size = cap;
    if (bs->GetMemoryMap(&size, map, &key, &dsize, &dver) != EFI_SUCCESS) {
      if (tries == 0) {
        fail("GetMemoryMap");
        return; /* ExitBootServices not called yet */
      }
      break;
    }
    if (bs->ExitBootServices(image, key) == EFI_SUCCESS) {
      /*
       * Disable interrupts before going on. During Boot Services, interrupts
       * are enabled on x64 (UEFI 2.11, 2.3.4). ExitBootServices stops the timer
       * and the watchdog, but does not say it clears IF (7.4.6).
       * The IDT still belongs to the firmware, so an interrupt would jump into
       * firmware code and memory that nobody owns any more. The kernel is
       * entered with IF=0. The retry path still uses Boot Services, so
       * interrupts stay enabled there.
       */
      __asm__ volatile("cli" ::: "memory");
      /* Firmware Boot Services and ConOut are no longer usable */
      console_detach_firmware();
      /* Hand the last map to the kernel (map is LoaderData, so it stays) */
      li->mmap_base = (UINT64)map;
      li->mmap_size = size;
      li->mmap_desc_size = dsize;
      li->mmap_desc_version = dver;
      ok("exit boot services (memory map: %lu entries)", size / dsize);
      info("-> kernel %#lx", entry);
      ((kernel_entry_t)entry)(li);
      fail("the kernel returned");
      halt();
    }
  }
  /* ExitBootServices has been called, so do not use the firmware any more */
  console_detach_firmware();
  fail("ExitBootServices");
  info("stopped. hold the power button to turn off.");
  halt();
}

/* Memory type names (shortened EFI_MEMORY_TYPE names, UEFI 2.11 7.2.1) */
static const char *const mem_type_names[] = {
    "Reserved",     "LoaderCode",  "LoaderData", "BootServicesCode", "BootServicesData",
    "RuntimeCode",  "RuntimeData", "Conventional", "Unusable",       "ACPIReclaim",
    "ACPINVS",      "MMIO",        "MMIOPort",   "PalCode",          "Persistent",
};
#define MEM_TYPES (sizeof(mem_type_names) / sizeof(mem_type_names[0]))

/*
 * With make LOG=1: get the current memory map, print the number of entries and the
 * size per type, and add the output to LOG_FILE. It differs from the final map handed to the
 * kernel only by what the loader uses from here to ExitBootServices (the memory
 * for the map, for example).
 */
static void log_memory_map(EFI_BOOT_SERVICES *bs, EFI_HANDLE device) {
  UINTN size = 0, key, dsize;
  UINT32 dver;
  void *map = 0;
  UINT64 entries[MEM_TYPES + 1] = {0}, pages[MEM_TYPES + 1] = {0}; /* the last one is for unknown types */

  if (bs->GetMemoryMap(&size, map, &key, &dsize, &dver) !=
          EFI_BUFFER_TOO_SMALL ||
      bs->AllocatePool(EfiLoaderData, size + 8 * dsize, &map) != EFI_SUCCESS)
    return;
  size += 8 * dsize;
  if (bs->GetMemoryMap(&size, map, &key, &dsize, &dver) != EFI_SUCCESS ||
      dsize < sizeof(EFI_MEMORY_DESCRIPTOR))
    return;
  info("memory map (before ExitBootServices): %lu entries of %lu bytes",
       size / dsize, dsize);
  for (UINTN off = 0; off + dsize <= size; off += dsize) {
    const EFI_MEMORY_DESCRIPTOR *d = (const EFI_MEMORY_DESCRIPTOR *)((UINT8 *)map + off);
    UINT32 t = d->Type < MEM_TYPES ? d->Type : MEM_TYPES;
    entries[t]++;
    pages[t] += d->NumberOfPages;
  }
  info("  %-18s %7s %9s", "type", "entries", "KiB");
  for (UINT32 t = 0; t <= MEM_TYPES; t++)
    if (entries[t])
      info("  %-18s %7lu %9lu", t < MEM_TYPES ? mem_type_names[t] : "(other)", entries[t],
           pages[t] * 4);

  if (save_log(bs, device))
    ok("wrote %s (make LOG=1)", LOG_FILE);
}

/*
 * The function elf_load uses to get memory for the kernel. ctx is Boot Services. The
 * pages at p_paddr are taken from the firmware with AllocatePages(AllocateAddress)
 * (7.2.1). The address can be used as is (the firmware maps memory 1:1)
 */
static int alloc_kernel_pages(void *ctx, uint64_t addr, uint64_t pages,
                              void **where) {
  EFI_BOOT_SERVICES *bs = ctx;
  EFI_PHYSICAL_ADDRESS a = addr;
  if (bs->AllocatePages(AllocateAddress, EfiLoaderData, pages, &a) !=
      EFI_SUCCESS)
    return 0;
  *where = (void *)a;
  return 1;
}

/*
 * Take the GPT GUID of the partition this loader was loaded from (device) out of the
 * Hard Drive node of its Device Path and put it in part_guid (boot_part_guid of the
 * handoff; the byte order is described at the top of uefi_loader.h). Stays 0 if not
 * available (an MBR disk, QEMU's fat:rw:, and so on)
 */
static void find_part_guid(EFI_BOOT_SERVICES *bs, EFI_HANDLE device) {
  EFI_DEVICE_PATH_PROTOCOL *p;

  if (bs->HandleProtocol(device, &device_path_guid, (void **)&p) !=
      EFI_SUCCESS) {
    info("boot partition: no device path");
    return;
  }
  for (;;) {
    UINTN len = p->Length[0] | p->Length[1] << 8;
    if (p->Type == DEVICE_PATH_TYPE_END || len < 4)
      break;
    if (p->Type == DEVICE_PATH_TYPE_MEDIA &&
        p->SubType == DEVICE_PATH_SUBTYPE_HARD_DRIVE &&
        len >= sizeof(HARD_DRIVE_MEDIA_DEVICE_PATH)) {
      const HARD_DRIVE_MEDIA_DEVICE_PATH *hd =
          (const HARD_DRIVE_MEDIA_DEVICE_PATH *)p;
      const UINT8 *g = hd->PartitionSignature;
      if (hd->PartitionFormat != PARTITION_FORMAT_GPT ||
          hd->SignatureType != DISK_SIGNATURE_GUID) {
        info("boot partition: partition %u is not on a GPT disk", hd->PartitionNumber);
        return;
      }
      for (int i = 0; i < 16; i++)
        part_guid[i] = g[i];
      /* As text, the first three fields are read in reverse (top of uefi_loader.h) */
      ok("boot partition %u, sectors %lu+%lu, GUID "
         "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
         hd->PartitionNumber, hd->PartitionStart, hd->PartitionSize, g[3],
         g[2], g[1], g[0], g[5], g[4], g[7], g[6], g[8], g[9], g[10], g[11],
         g[12], g[13], g[14], g[15]);
      return;
    }
    p = (EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)p + len);
  }
  info("boot partition: no hard drive node in the device path");
}

/* Split the UEFI revision (Hdr.Revision) to print it as "2.4" or "2.7" */
static void uefi_version(UINT32 rev, UINT32 *major, UINT32 *minor) {
  *major = rev >> 16;
  *minor = (rev & 0xffff) / 10; /* 2.40 is 0x00020028 (40). Make it 2.4 */
}

/* Convert a UEFI string (UTF-16) to ASCII. Non-ASCII characters become ? */
static void to_ascii(const CHAR16 *s, char *buf, UINTN size) {
  UINTN i = 0;

  for (; s && s[i] && i + 1 < size; i++)
    buf[i] = s[i] < 0x80 ? (char)s[i] : '?';
  buf[i] = '\0';
}

static int guid_eq(const EFI_GUID *a, const EFI_GUID *b) {
  const UINT8 *x = (const UINT8 *)a, *y = (const UINT8 *)b;
  for (int i = 0; i < 16; i++)
    if (x[i] != y[i])
      return 0;
  return 1;
}

/*
 * Find the ACPI RSDP in the EFI configuration table. 2.0 first, then 1.0.
 * UEFI Specification 2.11, 4.6.1.1, says tables from ACPI 2.0 on are published
 * with EFI_ACPI_20_TABLE_GUID, so 2.0 is used when present. The RSDP layout is
 * the one in the ACPI specification (RSDP section). The tables live in ACPI
 * memory and survive ExitBootServices. Returns 0 if not found
 */
static UINT64 find_acpi_rsdp(EFI_SYSTEM_TABLE *st) {
  UINT64 v1 = 0;
  for (UINTN i = 0; i < st->NumberOfTableEntries; i++) {
    EFI_CONFIGURATION_TABLE *t = &st->ConfigurationTable[i];
    if (guid_eq(&t->VendorGuid, &acpi20_guid))
      return (UINT64)t->VendorTable;
    if (guid_eq(&t->VendorGuid, &acpi10_guid))
      v1 = (UINT64)t->VendorTable;
  }
  return v1;
}

/*
 * Read the config file into cfg. Only when the file does not exist (EFI_NOT_FOUND),
 * fall back to the default (\kernel.elf only). Any other read error, a file too
 * large, or a syntax error prints the reason with [FAIL] and returns 0. An unknown
 * key prints one line with info and parsing goes on
 */
static int read_config(EFI_BOOT_SERVICES *bs, EFI_HANDLE device) {
  int n = read_small_file(bs, device, L"" CONFIG_FILE, config_text,
                          sizeof(config_text));
  if (n == -1) {
    config_default(&cfg);
    ok("no %s; using %s", CONFIG_FILE, cfg.kernel);
    return 1;
  }
  if (n < 0) {
    fail("%s: cannot read", CONFIG_FILE);
    return 0;
  }
  if (n > CONFIG_FILE_MAX) {
    fail("%s: larger than %u bytes", CONFIG_FILE, (unsigned)CONFIG_FILE_MAX);
    return 0;
  }
  const struct config_ops ops = {info, fail};
  if (!config_parse(config_text, (size_t)n, &cfg, &ops))
    return 0;
  ok("read %s (kernel %s, modules %u)", CONFIG_FILE, cfg.kernel,
     cfg.module_count);
  return 1;
}

/* Convert a path from the config file (ASCII, checked by config_parse) to UEFI UTF-16 */
static CHAR16 *path16(const char *path) {
  static CHAR16 buf[CONFIG_PATH_MAX + 1];
  UINTN i = 0;
  for (; path[i]; i++)
    buf[i] = (CHAR16)(unsigned char)path[i];
  buf[i] = 0;
  return buf;
}

/* When read_file fails, add which line of the config file named that file */
static void say_line(const char *key, unsigned line) {
  if (line)
    info("  (%s= on line %u of %s)", key, line, CONFIG_FILE);
}

/* Copy the NUL-terminated string src to dst (config_parse keeps the length within the limit) */
static void copy_str(char *dst, const char *src) {
  while ((*dst++ = *src++))
    ;
}

/*
 * Get the block handed to the kernel (struct handoff), zero it, and fill in the fields
 * the loader knows now. Call it after the kernel is placed (so that AllocateAnyPages
 * does not take the kernel's p_paddr). The map fields (mmap_*) are written by
 * exit_and_jump after ExitBootServices. Returns 0 on failure
 */
static struct handoff *make_handoff(EFI_BOOT_SERVICES *bs, EFI_SYSTEM_TABLE *st) {
  EFI_PHYSICAL_ADDRESS a = 0;
  UINTN pages = (sizeof(struct handoff) + 4095) / 4096;
  if (bs->AllocatePages(AllocateAnyPages, EfiLoaderData, pages, &a) != EFI_SUCCESS) {
    fail("out of memory for the handoff (%lu pages)", pages);
    return 0;
  }
  struct handoff *h = (struct handoff *)a;
  UINT8 *p = (UINT8 *)h;
  for (UINTN i = 0; i < sizeof(*h); i++)
    p[i] = 0;

  struct uefi_loader_info *li = &h->info;
  li->magic = UEFI_LOADER_MAGIC;
  li->version = UEFI_LOADER_VERSION;
  li->size = sizeof(*li);
  li->fb_base = screen.base;
  li->fb_size = screen.size;
  li->fb_width = screen.width;
  li->fb_height = screen.height;
  li->fb_pitch = screen.stride * 4; /* only 4-byte pixel formats are accepted (find_screen) */
  li->fb_format = screen.format;
  li->acpi_rsdp = find_acpi_rsdp(st);
  li->efi_system_table = (UINT64)st;
  li->modules = (UINT64)h->modules;
  li->module_count = 0;
  li->module_entry_size = sizeof(struct uefi_loader_module);
  copy_str(h->cmdline, cfg.cmdline); /* "" if not given (config_default, config_parse) */
  li->cmdline = (UINT64)h->cmdline;
  for (int i = 0; i < 16; i++)
    li->boot_part_guid[i] = part_guid[i];
  return h;
}

/*
 * Read the module= files in the order written and add them to the list. The contents go
 * to 4 KiB-aligned addresses from AllocatePages (the firmware chooses the address).
 * Names are copied as written in the config file. If a file cannot be read, print
 * [FAIL] and return 0
 */
static int load_modules(EFI_BOOT_SERVICES *bs, EFI_HANDLE device, struct handoff *h) {
  for (unsigned i = 0; i < cfg.module_count; i++) {
    void *buf;
    UINTN size;
    if (!read_file_pages(bs, device, path16(cfg.module[i]), &buf, &size)) {
      say_line("module", cfg.module_line[i]);
      return 0;
    }
    copy_str(h->names[i], cfg.module[i]);
    h->modules[i].base = (UINT64)buf;
    h->modules[i].size = size;
    h->modules[i].name = (UINT64)h->names[i];
    h->info.module_count = i + 1;
    ok("module %s (%lu bytes) at %#lx", cfg.module[i], size, (UINT64)buf);
  }
  return 1;
}

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
  EFI_BOOT_SERVICES *bs = st->BootServices;
  EFI_LOADED_IMAGE_PROTOCOL *li;
  EFI_HANDLE device = 0;
  char vendor[32];
  UINT32 major, minor;

  console_init(st);
  if (!find_screen(bs) ||
      !console_attach_screen(screen.base, screen.width, screen.height, screen.stride,
                             screen.format == UEFI_LOADER_FB_BGRX)) {
    /* Without a screen, stop (the handoff can say "no screen" with fb_base = 0, but this is not used yet) */
    fail("no usable screen (GOP)");
    stop(bs, 0);
  }

  to_ascii(st->FirmwareVendor, vendor, sizeof(vendor));
  uefi_version(st->Hdr.Revision, &major, &minor);
  info("uefi-loader  (UEFI %u.%u, %s)", major, minor, vendor);
  info("");
  ok("screen %ux%u, stride %u, %s", screen.width, screen.height, screen.stride,
     screen.format == UEFI_LOADER_FB_BGRX ? "BGR" : "RGB");

  /* Find the device this loader was loaded from (the USB stick) */
  if (bs->HandleProtocol(image, &loaded_image_guid, (void **)&li) !=
      EFI_SUCCESS) {
    fail("LoadedImage");
    stop(bs, 0);
  }
  device = li->DeviceHandle;
  find_part_guid(bs, device);

  void *kbuf;
  UINTN ksize;
  struct elf_image kernel;
  const struct elf_load_ops kernel_ops = {alloc_kernel_pages, fail, bs};
  /* read_file and elf_load print the reason with fail() and then return 0 on failure */
  if (!read_config(bs, device))
    stop(bs, device);
  if (!read_file(bs, device, path16(cfg.kernel), &kbuf, &ksize)) {
    say_line("kernel", cfg.kernel_line);
    stop(bs, device);
  }
  ok("read %s (%lu bytes)", cfg.kernel, ksize);
  if (!elf_load(kbuf, ksize, &kernel_ops, &kernel))
    stop(bs, device);
  ok("load %#lx-%#lx (%lu segments), entry %#lx", kernel.start, kernel.end,
     kernel.segments, kernel.entry);

  /* After placing the kernel, get memory for the handoff and read the modules */
  struct handoff *h = make_handoff(bs, st);
  if (!h || !load_modules(bs, device, h))
    stop(bs, device);
  ok("cmdline \"%s\"", h->cmdline);

  if (LOG_ALWAYS)
    log_memory_map(bs, device);

  /* This is the last line that also goes to COM1 (after ExitBootServices, screen only) */
  info("handing over at %#lx (%u modules)", (UINT64)&h->info, h->info.module_count);
  exit_and_jump(image, bs, kernel.entry, &h->info);
  /* Failed before ExitBootServices was called. Boot Services are still usable */
  stop(bs, device);
  return EFI_SUCCESS; /* stop does not return */
}
