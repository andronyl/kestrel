/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _MULTIBOOT_H
#define _MULTIBOOT_H

#include <kernel.h>

#define MULTIBOOT_BOOTLOADER_MAGIC	0x2BADB002

#define MB_INFO_MEMORY		0x00000001
#define MB_INFO_CMDLINE		0x00000004
#define MB_INFO_MODS		0x00000008
#define MB_INFO_MEM_MAP		0x00000040

struct multiboot_info {
	uint32_t flags;
	uint32_t mem_lower;
	uint32_t mem_upper;
	uint32_t boot_device;
	uint32_t cmdline;
	uint32_t mods_count;
	uint32_t mods_addr;
	uint32_t syms[4];
	uint32_t mmap_length;
	uint32_t mmap_addr;
} __packed;

struct multiboot_mmap_entry {
	uint32_t size;
	uint64_t addr;
	uint64_t len;
	uint32_t type;
} __packed;

#define MULTIBOOT_MEMORY_AVAILABLE	1

struct multiboot_module {
	uint32_t mod_start;
	uint32_t mod_end;
	uint32_t string;
	uint32_t reserved;
} __packed;

#endif
