/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SIGNAL_H
#define _SIGNAL_H

#include <sys/types.h>
#include <abi/signal.h>

typedef __k_sigset_t	sigset_t;
typedef int		sig_atomic_t;
typedef void		(*sighandler_t)(int);

#define NSIG		_NSIG

#define SIG_DFL		((sighandler_t)__SIG_DFL)
#define SIG_IGN		((sighandler_t)__SIG_IGN)
#define SIG_ERR		((sighandler_t)__SIG_ERR)

struct sigaction {
	void		(*sa_handler)(int);
	sigset_t	sa_mask;
	int		sa_flags;
	void		(*sa_restorer)(void);
};

sighandler_t signal(int sig, sighandler_t handler);
int sigaction(int sig, const struct sigaction *restrict act,
    struct sigaction *restrict oact);
int sigprocmask(int how, const sigset_t *restrict set,
    sigset_t *restrict oset);
int sigpending(sigset_t *set);
int sigsuspend(const sigset_t *mask);
int sigemptyset(sigset_t *set);
int sigfillset(sigset_t *set);
int sigaddset(sigset_t *set, int sig);
int sigdelset(sigset_t *set, int sig);
int sigismember(const sigset_t *set, int sig);
int kill(pid_t pid, int sig);
int killpg(pid_t pgrp, int sig);
int raise(int sig);
void psignal(int sig, const char *msg);
char *strsignal(int sig);

#endif
