/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _PTY_H
#define _PTY_H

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
