/* SPDX-License-Identifier: BSD-2-Clause */
/* Mount tables: /proc/mounts (what is mounted) and /etc/fstab. */
#ifndef _MNTENT_H
#define _MNTENT_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stdio.h>
#include <paths.h>

#define MOUNTED		_PATH_MOUNTED
#define MNTTAB		_PATH_MNTTAB

#define MNTTYPE_IGNORE	"ignore"
#define MNTTYPE_SWAP	"swap"
#define MNTOPT_DEFAULTS	"defaults"
#define MNTOPT_RO	"ro"
#define MNTOPT_RW	"rw"
#define MNTOPT_NOSUID	"nosuid"
#define MNTOPT_NOAUTO	"noauto"

struct mntent {
	char	*mnt_fsname;
	char	*mnt_dir;
	char	*mnt_type;
	char	*mnt_opts;
	int	mnt_freq;
	int	mnt_passno;
};

FILE *setmntent(const char *file, const char *mode);
struct mntent *getmntent(FILE *f);
struct mntent *getmntent_r(FILE *f, struct mntent *ent, char *buf, int size);
int addmntent(FILE *f, const struct mntent *ent);
int endmntent(FILE *f);
char *hasmntopt(const struct mntent *ent, const char *opt);

__END_DECLS

#endif
