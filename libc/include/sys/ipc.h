/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_IPC_H
#define _SYS_IPC_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>

struct ipc_perm {
	uid_t	uid, gid;	/* owner */
	uid_t	cuid, cgid;	/* creator */
	mode_t	mode;
	int	__seq;
};

#define IPC_CREAT	01000
#define IPC_EXCL	02000
#define IPC_NOWAIT	04000

#define IPC_PRIVATE	((key_t)0)

#define IPC_RMID	0
#define IPC_SET		1
#define IPC_STAT	2

key_t ftok(const char *path, int id);

__END_DECLS

#endif
