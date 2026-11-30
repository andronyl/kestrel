/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The kernel is linked to run at KERNEL_BASE + 1 MiB but is loaded at
 * 1 MiB physical.  The entry point is given as a physical address since
 * the boot loader jumps to it with paging disabled.
 */
OUTPUT_FORMAT(elf32-i386)
ENTRY(_start_phys)

KERNEL_BASE = 0xC0000000;
KERNEL_LOAD = 0x00100000;

SECTIONS
{
	. = KERNEL_BASE + KERNEL_LOAD;
	_kernel_start = .;

	.text : AT(ADDR(.text) - KERNEL_BASE) {
		KEEP(*(.multiboot))
		*(.text .text.*)
	}

	.rodata ALIGN(4096) : AT(ADDR(.rodata) - KERNEL_BASE) {
		*(.rodata .rodata.*)
	}

	.data ALIGN(4096) : AT(ADDR(.data) - KERNEL_BASE) {
		*(.data .data.*)
	}

	.bss ALIGN(4096) : AT(ADDR(.bss) - KERNEL_BASE) {
		*(COMMON)
		*(.bss .bss.*)
	}

	. = ALIGN(4096);
	_kernel_end = .;

	_start_phys = _start - KERNEL_BASE;

	/DISCARD/ : {
		*(.comment)
		*(.note .note.*)
		*(.eh_frame .eh_frame_hdr)
	}
}
