# SPDX-License-Identifier: MIT
# Copyright (c) 2026 hidetzu
#
# The example kernel. Every target runs on the host (Linux).
#   make         build build/kernel.elf
#   make check   check the shape of the ELF (check-elf.sh) and test the drawing code on the host (test)
#   make test    test the drawing code (draw.c) with the host clang under ASan and UBSan
#   make clean   remove build/

# The directory that holds the handoff header (uefi_loader.h). This is the only line to change
UEFI_LOADER_INCLUDE := ../../include

CC      := clang
LD      := ld.lld
HOSTCC  := clang
BUILD   := build

# The address of ". = " in kernel.ld. check-elf.sh compares the entry point and the first PT_LOAD with it
KERNEL_BASE := $(shell sed -n 's/^ *\. *= *\(0x[0-9a-fA-F]*\);.*/\1/p' kernel.ld)

# --target=x86_64-unknown-elf: ELF, with the System V ABI calling convention (arguments from rdi)
# -ffreestanding: compile on the assumption that there is no host library
# -fno-pic: make an ET_EXEC that runs at the address fixed in kernel.ld (the loader does not relocate)
# -mno-red-zone: do not use the area below the stack pointer (so interrupts cannot clobber it)
# -mgeneral-regs-only: do not use SSE and other such registers (the kernel has not set them up)
# -fno-stack-protector: no stack protector, since its runtime functions are not there
CFLAGS := --target=x86_64-unknown-elf -ffreestanding -fno-pic -mno-red-zone \
          -mgeneral-regs-only -fno-stack-protector -O2 -Wall -Wextra -Werror \
          -I$(UEFI_LOADER_INCLUDE)
# -z max-page-size=0x1000: align PT_LOAD to 4 KiB (instead of the default 2 MiB)
LDFLAGS := -T kernel.ld -static -nostdlib -z max-page-size=0x1000

OBJS := $(BUILD)/entry.o $(BUILD)/kernel.o $(BUILD)/draw.o

all: $(BUILD)/kernel.elf

$(BUILD)/%.o: %.c draw.h $(UEFI_LOADER_INCLUDE)/uefi_loader.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: %.S
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/kernel.elf: $(OBJS) kernel.ld
	$(LD) $(LDFLAGS) -o $@ $(OBJS)

check: $(BUILD)/kernel.elf test
	sh check-elf.sh $(BUILD)/kernel.elf $(KERNEL_BASE)
	@echo "check: negative controls (each must be rejected)"
	@$(LD) $(LDFLAGS) -z max-page-size=0x200000 -o $(BUILD)/bad-align.elf $(OBJS)
	@! sh check-elf.sh $(BUILD)/bad-align.elf $(KERNEL_BASE)
	@$(LD) -T kernel.ld -pie -nostdlib -z max-page-size=0x1000 -z notext -o $(BUILD)/bad-pie.elf $(OBJS)
	@! sh check-elf.sh $(BUILD)/bad-pie.elf $(KERNEL_BASE)
	@! sh check-elf.sh $(BUILD)/kernel.elf 0x200000
	@echo "check: all ok"

# Recompiled every time (about a second). The sanitizers need compiler-rt (the compiler-rt package on Arch Linux)
test:
	@mkdir -p $(BUILD)
	$(HOSTCC) -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined \
	    -fno-sanitize-recover=all -I$(UEFI_LOADER_INCLUDE) \
	    -o $(BUILD)/draw_test test/draw_test.c draw.c
	$(BUILD)/draw_test

clean:
	rm -rf $(BUILD)

.PHONY: all check test clean
