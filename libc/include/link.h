/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _LINK_H
#define _LINK_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <elf.h>
#include <stddef.h>

#define ElfW(type)	Elf32_##type

struct dl_phdr_info {
	Elf32_Addr		dlpi_addr;	/* load bias */
	const char		*dlpi_name;
	const Elf32_Phdr	*dlpi_phdr;
	Elf32_Half		dlpi_phnum;
	unsigned long long	dlpi_adds;
	unsigned long long	dlpi_subs;
	size_t			dlpi_tls_modid;
	void			*dlpi_tls_data;
};

int dl_iterate_phdr(int (*cb)(struct dl_phdr_info *info, size_t size,
    void *data), void *data);

__END_DECLS

#endif
