/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_IOCTL_H
#define _SYS_IOCTL_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <abi/socket.h>
#include <abi/termios.h>
#include <bits/winsize.h>

int ioctl(int fd, unsigned long req, ...);

__END_DECLS

#endif
