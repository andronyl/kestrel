/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The kernel is loaded at 1 MiB physical and runs at KERNEL_BASE + 1 MiB.
 *
 * The boot loader enters it with paging disabled, so the Multiboot header
 * and the code that turns paging on (.boot) are linked at their physical
 * addresses.  The entry point is therefore a valid address inside a
 * segment whose virtual and physical addresses agree, as GRUB requires.
 * Everything else is linked in the higher half.
 */
OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)

KERNEL_BASE = 0xC0000000;
KERNEL_LOAD = 0x00100000;

SECTIONS
{
	. = KERNEL_LOAD;
	_kernel_start = . + KERNEL_BASE;

	.boot : {
		KEEP(*(.multiboot))
		*(.boot.text)
	}

	. = ALIGN(4096) + KERNEL_BASE;

	.text : AT(ADDR(.text) - KERNEL_BASE) {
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

	/DISCARD/ : {
		*(.comment)
		*(.note .note.*)
		*(.eh_frame .eh_frame_hdr)
	}
}
