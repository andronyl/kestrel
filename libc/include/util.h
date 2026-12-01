/* SPDX-License-Identifier: BSD-2-Clause */
/* BSD name for <pty.h>. */
#ifndef _UTIL_H
#define _UTIL_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <termios.h>
#include <sys/ioctl.h>

int openpty(int *master, int *slave, char *name,
    const struct termios *termp, const struct winsize *winp);
pid_t forkpty(int *master, char *name, const struct termios *termp,
    const struct winsize *winp);
int login_tty(int fd);

__END_DECLS

#endif
