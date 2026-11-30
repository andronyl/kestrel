/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Multiboot entry point.  We arrive in 32-bit protected mode with paging
 * off, %eax holding the boot loader magic and %ebx the physical address of
 * the multiboot information structure.
 *
 * Paging is enabled with a temporary page directory that maps the first
 * 16 MiB of physical memory both at 0 (so the instruction after the CR0
 * write still executes) and at KERNEL_BASE.  vmm_init() replaces it.
 */
#define KERNEL_BASE	0xC0000000
#define MB_MAGIC	0x1BADB002
#define MB_FLAGS	0x00000003	/* align modules, provide memory map */

#define PDE_4M		0x83		/* present | writable | 4 MiB page */
#define BOOT_MAP_PDES	4

	.section .multiboot, "a"
	.align 4
	.long	MB_MAGIC
	.long	MB_FLAGS
	.long	-(MB_MAGIC + MB_FLAGS)

	.section .data
	.align 4096
	.globl	boot_pgdir
boot_pgdir:
	.set	i, 0
	.rept	BOOT_MAP_PDES
	.long	(i << 22) | PDE_4M
	.set	i, i + 1
	.endr
	.fill	(KERNEL_BASE >> 22) - BOOT_MAP_PDES, 4, 0
	.set	i, 0
	.rept	BOOT_MAP_PDES
	.long	(i << 22) | PDE_4M
	.set	i, i + 1
	.endr
	.fill	1024 - (KERNEL_BASE >> 22) - BOOT_MAP_PDES, 4, 0

	.section .bss
	.align 16
	.globl	boot_stack, boot_stack_top
boot_stack:
	.skip	16384
boot_stack_top:

	/* Linked at its physical address: runs before paging is on. */
	.section .boot.text, "ax"
	.globl	_start
_start:
	cli
	cld
	movl	$(boot_pgdir - KERNEL_BASE), %ecx
	movl	%ecx, %cr3

	movl	%cr4, %ecx
	orl	$0x00000010, %ecx	/* CR4.PSE */
	movl	%ecx, %cr4

	movl	%cr0, %ecx
	orl	$0x80010000, %ecx	/* CR0.PG | CR0.WP */
	movl	%ecx, %cr0

	movl	$higher_half, %ecx
	jmp	*%ecx

	.section .text
higher_half:
	movl	$boot_stack_top, %esp
	xorl	%ebp, %ebp
	pushl	%ebx
	pushl	%eax
	call	kmain
2:
	cli
	hlt
	jmp	2b
