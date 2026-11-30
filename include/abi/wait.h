/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_WAIT_H
#define _ABI_WAIT_H

#define WNOHANG		1
#define WUNTRACED	2
#define WCONTINUED	8

/*
 * Status word layout (traditional Unix encoding):
 *   exited:     (code & 0xff) << 8
 *   signalled:  signo (bit 7 set if a core would have been dumped)
 *   stopped:    (signo << 8) | 0x7f
 *   continued:  0xffff
 */
#define __W_EXITCODE(code, sig)	(((code) << 8) | (sig))
#define __W_STOPCODE(sig)	(((sig) << 8) | 0x7f)
#define __W_CONTINUED		0xffff

#define WEXITSTATUS(s)	(((s) >> 8) & 0xff)
#define WTERMSIG(s)	((s) & 0x7f)
#define WSTOPSIG(s)	WEXITSTATUS(s)
#define WIFEXITED(s)	(WTERMSIG(s) == 0)
#define WIFSIGNALED(s)	(((s) & 0x7f) != 0 && ((s) & 0x7f) != 0x7f)
#define WIFSTOPPED(s)	(((s) & 0xff) == 0x7f)
#define WIFCONTINUED(s)	((s) == __W_CONTINUED)
#define WCOREDUMP(s)	((s) & 0x80)

#endif
