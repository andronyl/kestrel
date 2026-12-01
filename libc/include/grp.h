/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _GRP_H
#define _GRP_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>

struct group {
	char	*gr_name;
	char	*gr_passwd;
	gid_t	gr_gid;
	char	**gr_mem;
};

struct group *getgrnam(const char *name);
struct group *getgrgid(gid_t gid);

int getgrnam_r(const char *name, struct group *gr, char *buf, size_t size,
    struct group **result);
int getgrgid_r(gid_t gid, struct group *gr, char *buf, size_t size,
    struct group **result);
struct group *getgrent(void);
void setgrent(void);
void endgrent(void);
int getgrouplist(const char *user, gid_t group, gid_t *groups, int *ngroups);

/* Supplementary groups (BSD): Kestrel has none. */
int setgroups(size_t size, const gid_t *list);
int initgroups(const char *user, gid_t group);

__END_DECLS

#endif
