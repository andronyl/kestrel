/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_AUXV_H
#define _SYS_AUXV_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <elf.h>

unsigned long getauxval(unsigned long type);

__END_DECLS

#endif
