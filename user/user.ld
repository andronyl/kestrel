/* SPDX-License-Identifier: BSD-2-Clause */
/* Static user programs, loaded at the traditional i386 base address. */
OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)

PHDRS
{
	text PT_LOAD FILEHDR PHDRS;
	data PT_LOAD;
}

SECTIONS
{
	. = 0x08048000 + SIZEOF_HEADERS;

	.text : { *(.text .text.*) } :text
	.rodata : { *(.rodata .rodata.*) } :text

	. = ALIGN(4096);
	.data : { *(.data .data.*) } :data
	.bss : { *(.bss .bss.*) *(COMMON) } :data

	/DISCARD/ : {
		*(.comment)
		*(.note .note.*)
		*(.eh_frame .eh_frame_hdr)
	}
}
