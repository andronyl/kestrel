/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_SIGNAL_H
#define _ABI_SIGNAL_H

#include <abi/types.h>

#define SIGHUP		1
#define SIGINT		2
#define SIGQUIT		3
#define SIGILL		4
#define SIGTRAP		5
#define SIGABRT		6
#define SIGBUS		7
#define SIGFPE		8
#define SIGKILL		9
#define SIGUSR1		10
#define SIGSEGV		11
#define SIGUSR2		12
#define SIGPIPE		13
#define SIGALRM		14
#define SIGTERM		15
#define SIGCHLD		17
#define SIGCONT		18
#define SIGSTOP		19
#define SIGTSTP		20
#define SIGTTIN		21
#define SIGTTOU		22
#define SIGURG		23
#define SIGXCPU		24
#define SIGXFSZ		25
#define SIGVTALRM	26
#define SIGPROF		27
#define SIGWINCH	28
#define SIGSYS		31

#define _NSIG		32

#define SIG_BLOCK	0
#define SIG_UNBLOCK	1
#define SIG_SETMASK	2

#define SA_NOCLDSTOP	0x00000001
#define SA_NOCLDWAIT	0x00000002
#define SA_SIGINFO	0x00000004
#define SA_RESTORER	0x04000000
#define SA_ONSTACK	0x08000000
#define SA_RESTART	0x10000000
#define SA_NODEFER	0x40000000
#define SA_RESETHAND	0x80000000

#define __SIG_DFL	0
#define __SIG_IGN	1
#define __SIG_ERR	(-1)

/* si_code values */
#define SI_USER		0	/* kill() */
#define SI_TKILL	(-6)	/* tgkill() */
#define SI_KERNEL	0x80
#define SI_QUEUE	(-1)
#define SI_TIMER	(-2)
#define ILL_ILLOPC	1
#define ILL_ILLOPN	2
#define ILL_ILLADR	3
#define ILL_ILLTRP	4
#define ILL_PRVOPC	5
#define ILL_PRVREG	6
#define ILL_COPROC	7
#define ILL_BADSTK	8
#define FPE_INTDIV	1
#define FPE_INTOVF	2
#define FPE_FLTDIV	3
#define FPE_FLTOVF	4
#define FPE_FLTUND	5
#define FPE_FLTRES	6
#define FPE_FLTINV	7
#define FPE_FLTSUB	8
#define SEGV_MAPERR	1	/* nothing mapped there */
#define SEGV_ACCERR	2	/* mapped, but not with that access */
#define BUS_ADRALN	1
#define BUS_ADRERR	2
#define BUS_OBJERR	3
#define TRAP_BRKPT	1
#define TRAP_TRACE	2
#define CLD_EXITED	1
#define CLD_KILLED	2
#define CLD_DUMPED	3
#define CLD_TRAPPED	4
#define CLD_STOPPED	5
#define CLD_CONTINUED	6

/* What a SA_SIGINFO handler learns about the signal. */
struct __k_siginfo {
	int		si_signo;
	int		si_errno;
	int		si_code;
	__k_pid_t	si_pid;		/* sender, or the child for SIGCHLD */
	__k_uid_t	si_uid;
	__k_uint32	si_addr;	/* faulting address */
	int		si_status;	/* SIGCHLD: exit status or signal */
	long		si_band;
	int		__pad[8];
};

/* sigset_t bit for signal n is (1 << (n - 1)). */
struct __k_sigaction {
	__k_uint32	sa_handler;
	__k_sigset_t	sa_mask;
	__k_uint32	sa_flags;
	__k_uint32	sa_restorer;
};

#endif
