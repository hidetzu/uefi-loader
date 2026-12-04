# SPDX-License-Identifier: MIT
# Copyright (c) 2026 hidetzu
#
# Builds the UEFI loader (x86_64): build/BOOTX64.EFI.
# The loader reads the kernel named in \uefi-loader.conf on the same disk (or just \kernel.elf when
# there is no such file), places it, reads the module= files into memory, and hands everything over
# in the handoff structure (include/uefi_loader.h).
# This Makefile builds only the loader. The kernel and the disk image are built by the user of the
# loader (examples/minimal is an example).
#   make        build build/BOOTX64.EFI and build/compile_commands.json
#   make LOG=1  build a loader that adds to \uefi-loader.log on every boot (normally only on failure)
#   make EXTRA_CFLAGS=-Werror  build with warnings as errors (as CI does)
#   make test   run the host tests (test-elf, test-abi, test-screen, test-example, test-config; no QEMU)
#   make test-elf  test ELF loading (src/elf/) with a valid ELF and ELFs broken in one place each
#   make test-config  test reading the configuration file \uefi-loader.conf (src/config/) with valid
#               contents, invalid contents and the edges of the limits
#   make test-abi  check that the layout of the handoff header (include/uefi_loader.h) is the same
#               under the MS ABI and the System V ABI
#   make test-screen  test screen drawing (src/screen.c) on a small screen in host memory
#   make test-example  run make check of the example kernel (examples/minimal): the shape of the
#               ELF and how it reads the handoff structure
#   make test-example-boot  boot the example kernel from this loader in QEMU (OVMF) and check the
#               screen. Not part of make test (it uses QEMU)
#   make run-example  boot the example kernel from this loader in QEMU (OVMF) in a window, by hand
#   make clean  remove build/

CC      := clang
LD      := lld-link
BUILD   := build

# The compiler flags for the editor (clangd) are written with -MJ at compile time and collected into
# $(BUILD)/compile_commands.json (clangd finds it in build/ of a directory above the opened file)
# --target=x86_64-unknown-windows: a UEFI application has the same format (PE/COFF) and calling
#   convention (MS ABI) as Windows
# -ffreestanding: not a program running on an OS (there is no standard library)
# -fshort-wchar: make wchar_t 2 bytes (UEFI strings are UTF-16)
# -mno-red-zone: do not use the area below the stack pointer (so interrupts cannot clobber it)
# -fno-stack-protector: no stack protector, since its runtime functions are not there
# -I$(BUILD): read the generated build_config.h
# -Iinclude: the handoff contract between the loader and the kernel (uefi_loader.h)
# -Ifont: the screen font (font8x16.h; the generated file is in git, see "Font" in docs/internals.md)
CFLAGS  := --target=x86_64-unknown-windows -ffreestanding -fshort-wchar \
           -mno-red-zone -fno-stack-protector -Wall -Wextra -O2 -I$(BUILD) \
           -Iinclude -Ifont
# EXTRA_CFLAGS adds flags to the loader's build (CI passes -Werror, so a new warning fails there,
# while a build with another clang version on your machine still succeeds)
EXTRA_CFLAGS ?=
CFLAGS  += $(EXTRA_CFLAGS)

# /subsystem:efi_application: mark the PE file as a UEFI application
# /entry:efi_main: the first function called
# /nodefaultlib: do not link the Windows standard libraries
LDFLAGS := /subsystem:efi_application /entry:efi_main /nodefaultlib

EFI     := $(BUILD)/BOOTX64.EFI
CDB     := $(BUILD)/compile_commands.json

.PHONY: all test test-elf test-abi test-screen test-example test-example-boot test-config run-example clean FORCE

all: $(EFI) $(CDB)

# The parts of the loader (src/). src/elf/ is ELF loading that does not depend on UEFI.
# fmt.c formats strings, string.c has memset and memcpy (no standard library is linked, so the loader
# carries its own)
SRCS     := main.c console.c screen.c file.c elf/elf_load.c config/config.c efi.c fmt.c string.c
OBJS     := $(SRCS:%.c=$(BUILD)/%.o)
HDRS     := $(wildcard src/*.h) $(wildcard src/elf/*.h) $(wildcard src/config/*.h) $(wildcard include/*.h) font/font8x16.h

# Write the build settings (make LOG=1 and so on) to build/build_config.h. The file is replaced only
# when its contents change, so changing LOG rebuilds only main.o, which reads it
LOG ?= 0
$(BUILD)/build_config.h: FORCE
	@mkdir -p $(BUILD)
	@echo '#define LOG_ALWAYS $(LOG)' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

# Only main.c reads build_config.h. Its name differs from src/config/config.h, which reads the
# configuration file (it used to be build/config.h, and the two names clashed)
$(BUILD)/main.o: $(BUILD)/build_config.h

$(BUILD)/%.o: src/%.c $(HDRS) Makefile
	mkdir -p $(dir $@)
	rm -f $@.json
	$(CC) $(CFLAGS) -MJ $@.json -c $< -o $@

$(EFI): $(OBJS) Makefile
	mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) /out:$@ $(OBJS)

# Join the lines written by -MJ. Rewrite the file only when its contents change
$(CDB): $(OBJS)
	@{ echo '['; cat $(OBJS:%=%.json) | sed '$$ s/,[[:space:]]*$$//'; echo ']'; } > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

test: test-elf test-abi test-screen test-example test-config

# Test ELF loading on the host. Compile src/elf/elf_load.c together with test/elf_test.c using
# the host clang and run it (under a second; recompiled every time). The cases are described at the
# top of elf_test.c. -fsanitize: stop at once on a read outside the file. Needs compiler-rt
# (the compiler-rt package on Arch Linux)
ELF_TEST_SRCS := src/elf/elf_load.c test/elf_test.c
test-elf:
	@mkdir -p $(BUILD)/test
	@clang -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
	    -Isrc/elf -Itest -o $(BUILD)/test/loader-elf-test $(ELF_TEST_SRCS)
	@$(BUILD)/test/loader-elf-test

# Test reading the configuration file on the host. Compile src/config/config.c together with
# test/config_test.c and run it (same form as test-elf). The cases are described at the top of
# config_test.c. Before that, also compile config.c with the loader's target and CFLAGS (without the
# other include paths) to check that it builds without depending on UEFI or libc
CONFIG_TEST_SRCS := src/config/config.c test/config_test.c
test-config:
	@mkdir -p $(BUILD)/test
	@$(CC) --target=x86_64-unknown-windows -ffreestanding -fshort-wchar -mno-red-zone \
	    -fno-stack-protector -Wall -Wextra -Werror -O2 -c -o $(BUILD)/test/config-loader.o \
	    src/config/config.c
	@clang -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
	    -Isrc/config -o $(BUILD)/test/loader-config-test $(CONFIG_TEST_SRCS)
	@$(BUILD)/test/loader-config-test

# Pass the _Static_asserts of the handoff header (include/uefi_loader.h) on both targets.
# The targets and the flags that affect layout are the same as the CFLAGS of this Makefile and of
# the example kernel (examples/minimal/Makefile). -fsyntax-only, so nothing is built
ABI_TEST_SRC := test/uefi_loader_abi.c
test-abi:
	@clang --target=x86_64-unknown-windows -ffreestanding -fshort-wchar -mno-red-zone \
	    -Wall -Wextra -Werror -Iinclude -fsyntax-only $(ABI_TEST_SRC)
	@clang --target=x86_64-unknown-elf -ffreestanding -fno-pic -mno-red-zone -mgeneral-regs-only \
	    -Wall -Wextra -Werror -Iinclude -fsyntax-only $(ABI_TEST_SRC)
	@echo "test-abi: uefi_loader.h has the same layout under the MS ABI and the System V ABI"

# make check of the example kernel (examples/minimal): the shape of the ELF (check-elf.sh) and a
# host test of how it reads the handoff structure (test/draw_test.c). Shows whether a change to
# include/uefi_loader.h breaks the example. No QEMU (a few seconds)
test-example:
	@$(MAKE) --no-print-directory -s -C examples/minimal check

# Boot the example kernel from the loader in QEMU. For each case (two modules
# and a cmdline; no modules; no configuration file) build an ESP folder, boot it, and check the
# loader's output (module addresses aligned to 4 KiB, cmdline) and the screen drawn by the example
# (screendump: background color, white and orange squares, green in the top right). One more case
# names a module= file that does not exist and checks that the loader stops with [FAIL] and never
# enters the kernel, and one more checks the log file on a failure (\uefi-loader.log). Details at
# the top of test/example_boot.py. Output goes to build/test/example-boot/<case>/ (serial.log,
# screen.ppm).
# The location of OVMF can be changed with OVMF= (the directory, for the file names used by Arch's
# edk2-ovmf), or with OVMF_CODE= and OVMF_VARS= (the two files, when the names differ: on Ubuntu,
# OVMF_CODE=/usr/share/OVMF/OVMF_CODE_4M.fd OVMF_VARS=/usr/share/OVMF/OVMF_VARS_4M.fd)
OVMF      ?= /usr/share/edk2/x64
OVMF_CODE ?= $(OVMF)/OVMF_CODE.4m.fd
OVMF_VARS ?= $(OVMF)/OVMF_VARS.4m.fd
test-example-boot: $(EFI)
	@$(MAKE) --no-print-directory -s -C examples/minimal
	@python3 test/example_boot.py --efi $(EFI) --kernel examples/minimal/build/kernel.elf \
	    --out $(BUILD)/test/example-boot --ovmf-code $(OVMF_CODE) --ovmf-vars $(OVMF_VARS)

# Boot the example kernel from the loader in QEMU (OVMF) for a person to watch: the loader's lines
# appear in the terminal (serial) and the example draws in the QEMU window. Quit with Ctrl+C.
# The ESP folder is $(BUILD)/run-example/esp (shown to QEMU as a FAT disk). QEMUFLAGS adds options
# (for example QEMUFLAGS='-display none' to run without a window)
QEMUFLAGS ?=
RUN     := $(BUILD)/run-example
run-example: $(EFI)
	@$(MAKE) --no-print-directory -s -C examples/minimal
	@rm -rf $(RUN)
	@mkdir -p $(RUN)/esp/EFI/BOOT
	@cp $(EFI) $(RUN)/esp/EFI/BOOT/BOOTX64.EFI
	@cp examples/minimal/build/kernel.elf examples/minimal/uefi-loader.conf $(RUN)/esp/
	@cp $(OVMF_VARS) $(RUN)/OVMF_VARS.4m.fd
	qemu-system-x86_64 -machine q35 -m 256M \
	    -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
	    -drive if=pflash,format=raw,file=$(RUN)/OVMF_VARS.4m.fd \
	    -drive format=raw,file=fat:rw:$(RUN)/esp \
	    -serial stdio -net none $(QEMUFLAGS)

# Test screen drawing on the host. Compile src/screen.c together with test/screen_test.c using
# the host clang and run it. The screen is malloc'ed memory of exactly the right size (up to stride),
# so a write outside the screen stops ASan at once. The test checks that nothing is written into the
# gap after each row (between width and stride), line wrapping, scrolling, the pixel order (RGB and
# BGR) and the glyph pixels. Details at the top of screen_test.c
SCREEN_TEST_SRCS := src/screen.c test/screen_test.c
test-screen:
	@mkdir -p $(BUILD)/test
	@clang -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
	    -Isrc -Ifont -o $(BUILD)/test/loader-screen-test $(SCREEN_TEST_SRCS)
	@$(BUILD)/test/loader-screen-test

clean:
	rm -rf $(BUILD)
	$(MAKE) -C examples/minimal clean
