/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * The entry point of the example kernel. The loader jumps to the ELF's e_entry
 * (ENTRY(_start) in kernel.ld) using the System V ABI. rdi holds the address of
 * struct uefi_loader_info.
 *
 * On arrival, rsp is still the loader's stack (firmware memory). The contract says
 * the kernel provides its own stack, so first switch to it (inside .bss).
 * rdi is left untouched and passed on as the first argument of kernel_main.
 */
	.section .text.entry, "ax"
	.global _start
_start:
	/* IF=0 at entry is part of the contract. Disable interrupts anyway, just in case (there is no IDT of our own yet) */
	cli
	leaq stack_top(%rip), %rsp
	/* rsp must be a multiple of 16 just before call (System V ABI). stack_top is 16-byte aligned */
	call kernel_main

	/* kernel_main does not return. If it ever does, stop here */
1:	cli
	hlt
	jmp 1b

	/* The stack (16 KiB). It is in .bss, so it takes no space in the ELF file; the loader fills it with zeros */
	.section .bss
	.balign 16
stack_bottom:
	.skip 16384
stack_top:
