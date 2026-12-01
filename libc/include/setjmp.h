/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SETJMP_H
#define _SETJMP_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <signal.h>

/* ebx, esi, edi, ebp, esp, eip; then the signal mask for sigsetjmp. */
typedef unsigned long jmp_buf[6];
typedef struct {
	unsigned long	regs[6];
	int		saved;
	sigset_t	mask;
} sigjmp_buf[1];

int setjmp(jmp_buf env);
_Noreturn void longjmp(jmp_buf env, int val);
int _setjmp(jmp_buf env);
_Noreturn void _longjmp(jmp_buf env, int val);
int sigsetjmp(sigjmp_buf env, int savemask);
_Noreturn void siglongjmp(sigjmp_buf env, int val);

__END_DECLS

#endif
