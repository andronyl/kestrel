/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_DIRENT_H
#define _ABI_DIRENT_H

#include <abi/types.h>

#define DT_UNKNOWN	0
#define DT_FIFO		1
#define DT_CHR		2
#define DT_DIR		4
#define DT_BLK		6
#define DT_REG		8
#define DT_LNK		10
#define DT_SOCK		12

/*
 * getdents() fills a buffer with variable-length records.  d_reclen is
 * the distance to the next record and is always a multiple of 4.
 */
struct __k_dirent {
	__k_ino_t	d_ino;
	__k_uint32	d_off;
	unsigned short	d_reclen;
	unsigned char	d_type;
	char		d_name[];
};

#define __K_NAME_MAX	255

#endif
