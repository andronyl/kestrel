/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_WAIT_H
#define _SYS_WAIT_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <abi/wait.h>

pid_t wait(int *status);
pid_t waitpid(pid_t pid, int *status, int options);

__END_DECLS

#endif
