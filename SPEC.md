<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 hidetzu -->

# uefi-loader specification (what a kernel must do, what the loader promises)

uefi-loader is started by x86-64 UEFI firmware. It places a kernel (an ELF file) from the root
of the ESP (the FAT partition) in memory and, after `ExitBootServices`, jumps to its entry point.
This document describes what the kernel must do at that point and what the loader promises.

- The meaning of each field of the handoff structure (`struct uefi_loader_info`) and the rules for
  reading it are in the comment at the top of
  [include/uefi_loader.h](include/uefi_loader.h) and in the comment on each field.
  This document only points there; it does not copy the table
- Anything described as **promised** stays true even when the loader changes. Anything described as
  **not promised** must not be relied on by the kernel, even if it happens to be true today
- **Observed** means a value actually seen on QEMU (OVMF). It is not a promise

## 1. The kernel ELF

The loader reads `\kernel.elf` at the root of the ESP (this can be changed in the configuration
file; section 6). `elf_check` in `src/elf/elf_load.c` performs all checks before anything is
placed. If any check fails, the loader stops without allocating any memory. The only failure
after placing has begun is memory that the firmware is already using (section 1.3).

### 1.1 Format

- ELF64 (`e_ident[EI_CLASS]` is 64-bit), little-endian, `e_machine` is x86-64
- `e_type` is `ET_EXEC` (an executable that runs at fixed addresses). `ET_DYN` (PIE, shared
  libraries) is rejected
- `e_phentsize` is the size of `Elf64_Phdr`, and the program header table fits in the file
- `e_phoff` is a multiple of 8 (the alignment of `Elf64_Phdr`; the loader reads the table in place
  as structures). Linkers such as ld.lld place the table right after the header at offset 64,
  so this normally holds

### 1.2 How PT_LOAD segments are placed

- Only `PT_LOAD` segments are placed. Other types (`PT_INTERP`, `PT_DYNAMIC`, `PT_NOTE`, ...) are
  ignored
- The load address is `p_paddr` (a physical address). `p_vaddr` is ignored
- `p_filesz` bytes are copied from the file and the rest up to `p_memsz` is filled with zeros
  (`.bss`). `p_filesz > p_memsz` is rejected
- A `PT_LOAD` with `p_memsz` of 0 places nothing
- Relocations and dynamic linking are not processed. The kernel must run at the addresses it
  was linked for (`-fno-pic` and so on)
- For each `PT_LOAD`, the loader allocates from the firmware, in 4 KiB pages, from the start of
  the page containing `p_paddr` to the end of the page containing the segment's last byte
  (UEFI 2.11, 7.2.1: `AllocatePages` at a fixed address)

What the kernel must do:

- Align `p_paddr` to 4 KiB. Aligning `p_offset` to 4 KiB as well keeps the linker output simple
  (`-z max-page-size=0x1000`; with the default 2 MiB alignment the file becomes larger)
- Do not put two `PT_LOAD` segments in the same 4 KiB page. Each segment is allocated as whole
  pages, so the loader rejects segments that share a page (and therefore also segments whose bytes
  overlap) before anything is placed
- Place the segments in memory that is free in the firmware's map (`EfiConventionalMemory`).
  Avoid the first 1 MiB, which legacy PC conventions may still use (the example is placed at 1 MiB)

### 1.3 When the kernel cannot be placed

If the allocation fails, the loader shows `[FAIL] memory <start>-<end> is in use` (the page range
it tried to allocate) and stops. It does not jump to the kernel. Segments placed before that one
stay allocated (the loader stops anyway). This cannot be checked from the ELF alone, since it
depends on the firmware's memory map.

### 1.4 Higher-half kernels

The loader does not build any mappings of its own (section 3; it jumps with the firmware's
identity mapping). A kernel that runs at higher-half virtual addresses (for example
`0xffff8000_00000000` and above) should be built like this:

- Put the physical address in `p_paddr` and the virtual address in `p_vaddr` (`AT(...)` in the
  linker script)
- Make `e_entry` a physical address. The loader treats `e_entry` as a physical address and
  rejects it unless it lies inside `[p_paddr, p_paddr + p_memsz)` of some `PT_LOAD`
- Put the entry code where it can run at its physical address (position-independent assembly);
  it builds its own page tables and then moves to the higher half

## 2. Entry point and calling convention

- The entry point is `e_entry`. The loader `call`s it as a System V ABI (x86-64 psABI) function
- The first argument (`rdi`) holds the physical address of `struct uefi_loader_info`. The values
  of other registers are not promised
- The kernel must not return from the entry point. If it does, the loader shows
  `[FAIL] the kernel returned` and stops
- The normative rules for the handoff are in the comment at the top of `uefi_loader.h`
  ("Handoff")

## 3. CPU and memory state at entry

The loader jumps to the entry point after `ExitBootServices` succeeds. The only CPU state it
changes is `cli` (`exit_and_jump` in `src/main.c`; from reading the code). It does not touch CR0,
CR3, CR4, EFER, the GDT, the IDT, or MXCSR. Most of the state below is therefore what UEFI 2.11,
section 2.3.4, defines for the boot services period, left as it was.

### 3.1 Promised

| Item | Promise | Basis |
| --- | --- | --- |
| Running cores | Only the boot processor (BSP). Other cores are not started | 2.3.4 (a single processor during boot services) |
| Mode | 64-bit long mode, privilege level 0 | 2.3.4 (privilege level observed as CPL=0) |
| Paging | Enabled. Ranges in the UEFI memory map are identity-mapped (virtual address = physical address) | 2.3.4 |
| Selectors | Flat segments (base 0) | 2.3.4 |
| Interrupts | IF=0 (the loader executes `cli`) | Loader's choice. Under 2.3.4 interrupts are enabled during boot services |
| DF | 0 | 2.3.4. The psABI also requires DF=0 at function entry |
| Stack | `rsp` points to the return address pushed by `call`, and `rsp + 8` is a multiple of 16 (the psABI function entry state) | The loader uses `call` |
| Memory map | The map passed is the result of the last `GetMemoryMap` accepted by `ExitBootServices` | 7.2.3, 7.4.6 |
| Runtime services | The loader does not call `SetVirtualAddressMap` | 8.4.1. The normative rule is in the comment at the top of `uefi_loader.h` |

### 3.2 Not promised (the kernel sets these up itself)

| Item | Why it is not promised | Observed (QEMU 11.1.3, OVMF from edk2-ovmf 202608, `-cpu qemu64,+smep,+smap`) |
| --- | --- | --- |
| Mappings of ranges outside the memory map, especially the framebuffer | 2.3.4 requires the identity mapping only for ranges in the memory map. Other ranges depend on the implementation. Whether the GOP framebuffer appears in the map is not specified (inference) | Everything from 0 to 1 TiB was identity-mapped, and the framebuffer (0x80000000) was mapped writable |
| Mapping attributes (writable, executable) | 2.3.4 says ranges in the map may be read-only or non-executable | Part of the firmware's ranges (code, and the range containing the tables CR3 points to) was read-only, and 330 pages were NX. The 2 MiB page at 0x100000 where the kernel was placed was writable and executable |
| The firmware's page tables | As in the row above, they may be mapped read-only. The kernel should not modify the current tables; it should build its own and switch CR3 | CR3 = 0x1f401000. The 6 MiB from 0x1f400000 containing it was read-only |
| CR0.WP | Not defined by 2.3.4. Firmware may set it to protect the read-only pages above | 1 |
| EFER.NXE (NX) | Not defined by 2.3.4. A kernel that uses bit 63 in its own page tables sets it itself | 1 |
| SSE, x87 | 2.3.4 defines CR0.EM=0, CR0.TS=0, x87 control word 0x037F and MXCSR 0x1F80 during boot services, but says nothing about the CR4 bits that enable them (OSFXSR and so on). The kernel has to set these up itself, including saving state on task switches. The example uses `-mgeneral-regs-only` and does not use them | CR0 = 0x80010033 (PG, WP, NE, ET, MP, PE; EM=0, TS=0), CR4 = 0x668 (DE, PAE, MCE, OSFXSR, OSXMMEXCPT), FCW = 0x037F, MXCSR = 0x1F80 |
| Other CR4 bits (PGE, SMEP, SMAP, ...) | Not defined by 2.3.4 | SMEP and SMAP were not set even though the CPU had them. PGE was also 0 |
| GDT, IDT, TR | The firmware's (in firmware memory). The kernel loads its own IDT before enabling interrupts, and its own GDT and IDT before handing out firmware memory | GDT = 0x1fcc8000, IDT = 0x1bb8af58, CS = 0x38, TR = 0x48 |
| Amount of stack | `rsp` at entry is somewhere in the loader's stack (memory prepared by the firmware). The remaining amount is not promised. The kernel switches to its own stack first | `rsp` = 0x1fb78508 |
| Other general-purpose registers, XMM contents | Nothing is put in them | Leftover values from the loader |

How this was observed: `kernel.elf` from `examples/minimal/` and the current loader were put in an
ESP folder, a hardware breakpoint was set at `0x100000` (the entry point) through QEMU's gdb stub,
and at the stop `info registers`, `monitor info registers`, `monitor info mem` and
`monitor info tlb` were printed (2026-12-04). Not checked on real hardware.

## 4. The handoff structure (`struct uefi_loader_info`)

Field order, sizes and meanings are in [include/uefi_loader.h](include/uefi_loader.h) (0BSD; it
may be copied into a kernel as is). The rules for reading it (magic, version, how to use size,
rules for adding fields) are in one place, the comment at the top of the header, and are not
copied here.

Only additions not in the header are listed here.

- `boot_part_guid`: its content is defined in the comment at the top of the header. The GPT
  partition entry format is UEFI 2.11, 5.3.3, Table 5.6 (the Unique Partition GUID field). The
  loader takes it from the signature in the Hard Drive node (10.3.5.1) of the device path of the
  device it was loaded from
- `fb_*`: the current GOP (12.9.2) mode as is. The loader does not change the mode. The
  framebuffer mapping is not promised (section 3.2)
- `acpi_rsdp`: the ACPI 2.0 entry of the EFI configuration table (4.6.1). If absent, the 1.0
  entry. If neither exists, 0
- `efi_system_table`: runtime services and the configuration table are reached from here. Time
  (`GetTime`) is also obtained by the kernel through this table (the loader passes neither the
  time nor the TSC frequency)
- `modules`: in the order the `module=` lines appear in the configuration file (section 6).
  `module_count` may be 0. The name is the string as written in the configuration file (starting
  with `\`, like `\disk.img`)
- `cmdline`: the value of `cmdline=` in the configuration file (with leading and trailing spaces
  removed). If there is none, it points to `""`

## 5. Memory

- The memory type where handed-over data is placed, and when the kernel may reuse it, are in
  the comment at the top of `uefi_loader.h`
- The kernel's `PT_LOAD` segments are allocated with the same type, `EfiLoaderData`
  (`AllocatePages` from section 1.2, with type `EfiLoaderData`)
- The handoff structure, the module list and names, and the cmdline string are allocated together
  as one block with `AllocatePages` (outside the loader image; the firmware picks the address).
  The memory map is allocated with `AllocatePool`. Both are `EfiLoaderData`
- Module contents are placed at 4 KiB-aligned addresses (`AllocatePages`). The firmware picks the
  address (it may be above 4 GiB)
- Order: the kernel's `PT_LOAD` segments are placed first, and the handoff block and module
  buffers are allocated afterwards, so that allocations at firmware-chosen addresses cannot take
  the kernel's `p_paddr` first
- `EfiBootServicesCode` and `EfiBootServicesData` belong to the OS after `ExitBootServices`
  (UEFI 2.11, Table 7.10). However, at entry the stack, page tables, GDT and IDT may still be
  there. The kernel moves to its own stack, page tables, GDT and IDT before reusing them
- `EfiRuntimeServicesCode`, `EfiRuntimeServicesData`, `EfiACPIMemoryNVS` and so on must be
  preserved as Table 7.10 says
- How to walk the memory map (how to advance between entries) is in the comment at the top of
  `uefi_loader.h`. The entry format is UEFI 2.11, 7.2.3

## 6. Configuration file `\uefi-loader.conf`

The syntax is in the comment at the top of [src/config/config.h](src/config/config.h). What
reaches the kernel from this file is `modules` and `cmdline` of the handoff structure (section 4).
Load addresses and the entry point come from the ELF (section 1); they are not written in the
configuration file. If the file has an error, or a `kernel=` or `module=` file cannot be read, the
loader stops with `[FAIL]` and does not jump, so the kernel never starts with a module missing.

## 7. Example (`examples/minimal/`)

[examples/minimal/](examples/minimal/README.md) is the smallest kernel that follows this document.
Which sections it follows, and where, is in "How it follows SPEC.md" in its README.

## 8. Sources

The specifications this document refers to (with versions and the sections used) are listed in
[SOURCES.md](SOURCES.md). Where the loader's behavior is described, it was read from the code
(`src/main.c`, `src/elf/elf_load.c`, `src/config/config.c`) and `include/uefi_loader.h`.
