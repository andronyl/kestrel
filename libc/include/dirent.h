/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _DIRENT_H
#define _DIRENT_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <abi/dirent.h>

struct dirent {
	ino_t		d_ino;
	unsigned char	d_type;
	char		d_name[__K_NAME_MAX + 1];
};

typedef struct __DIR DIR;

DIR *opendir(const char *path);
DIR *fdopendir(int fd);
struct dirent *readdir(DIR *dir);
int closedir(DIR *dir);
void rewinddir(DIR *dir);
int dirfd(DIR *dir);
int alphasort(const struct dirent **a, const struct dirent **b);
int scandir(const char *path, struct dirent ***list,
    int (*filter)(const struct dirent *),
    int (*compar)(const struct dirent **, const struct dirent **));

int readdir_r(DIR *restrict d, struct dirent *restrict entry,
    struct dirent **restrict result);

__END_DECLS

#endif
