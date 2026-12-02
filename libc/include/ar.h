/* SPDX-License-Identifier: BSD-2-Clause */
/* The ar archive format: a magic string, then a header before each member. */
#ifndef _AR_H
#define _AR_H

#define ARMAG	"!<arch>\n"
#define SARMAG	8
#define ARFMAG	"`\n"

/* All fields are ASCII, padded with spaces. */
struct ar_hdr {
	char	ar_name[16];	/* name, ending in / */
	char	ar_date[12];	/* modification time, decimal */
	char	ar_uid[6];
	char	ar_gid[6];
	char	ar_mode[8];	/* octal */
	char	ar_size[10];	/* member size, decimal */
	char	ar_fmag[2];	/* ARFMAG */
};

#endif
