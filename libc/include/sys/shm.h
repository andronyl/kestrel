/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_SHM_H
#define _SYS_SHM_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/ipc.h>
#include <time.h>

#define SHM_RDONLY	010000
#define SHM_RND		020000
#define SHMLBA		4096

typedef unsigned short shmatt_t;

struct shmid_ds {
	struct ipc_perm	shm_perm;
	size_t		shm_segsz;
	pid_t		shm_lpid, shm_cpid;
	shmatt_t	shm_nattch;
	time_t		shm_atime, shm_dtime, shm_ctime;
};

void *shmat(int id, const void *addr, int flags);
int shmctl(int id, int cmd, struct shmid_ds *buf);
int shmdt(const void *addr);
int shmget(key_t key, size_t size, int flags);

__END_DECLS

#endif
