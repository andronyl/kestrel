/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <setjmp.h>
#include <stddef.h>
#include <signal.h>
#include <string.h>

#include "internal.h"

/*
 * <signal.h> defines sa_handler as a macro for the union member of the
 * user's struct; the kernel's struct has a plain field of that name.
 */
#undef sa_handler
#undef sa_sigaction

static int valid(int sig)
{
	if (sig <= 0 || sig >= NSIG) {
		errno = EINVAL;
		return 0;
	}
	return 1;
}

int sigaction(int sig, const struct sigaction *restrict act,
    struct sigaction *restrict oact)
{
	struct __k_sigaction kact, koact;

	if (!valid(sig))
		return -1;
	if (act) {
		kact.sa_handler = (unsigned long)act->__u.__handler;
		kact.sa_mask = act->sa_mask;
		kact.sa_flags = act->sa_flags | SA_RESTORER;
		kact.sa_restorer = (unsigned long)__restore_rt;
	}
	if (__SC3(sigaction, sig, act ? &kact : NULL,
	    oact ? &koact : NULL) < 0)
		return -1;
	if (oact) {
		oact->__u.__handler = (void (*)(int))koact.sa_handler;
		oact->sa_mask = koact.sa_mask;
		oact->sa_flags = koact.sa_flags & ~SA_RESTORER;
		oact->sa_restorer = (void (*)(void))koact.sa_restorer;
	}
	return 0;
}

/* BSD semantics: handlers stay installed and interrupted calls restart. */
sighandler_t signal(int sig, sighandler_t handler)
{
	struct sigaction sa = { .__u.__handler = handler, .sa_flags = SA_RESTART };
	struct sigaction old;

	sigemptyset(&sa.sa_mask);
	if (sigaction(sig, &sa, &old) < 0)
		return SIG_ERR;
	return old.__u.__handler;
}

int sigprocmask(int how, const sigset_t *restrict set,
    sigset_t *restrict oset)
{
	return __SC3(sigprocmask, how, set, oset);
}

int sigpending(sigset_t *set) { return __SC1(sigpending, set); }
int sigsuspend(const sigset_t *mask) { return __SC1(sigsuspend, mask); }

int sigemptyset(sigset_t *set)
{
	*set = 0;
	return 0;
}

int sigfillset(sigset_t *set)
{
	*set = ~(sigset_t)0;
	return 0;
}

int sigaddset(sigset_t *set, int sig)
{
	if (!valid(sig))
		return -1;
	*set |= 1u << (sig - 1);
	return 0;
}

int sigdelset(sigset_t *set, int sig)
{
	if (!valid(sig))
		return -1;
	*set &= ~(1u << (sig - 1));
	return 0;
}

int sigismember(const sigset_t *set, int sig)
{
	if (!valid(sig))
		return -1;
	return !!(*set & (1u << (sig - 1)));
}

/* Called by sigsetjmp (arch.S) after it has saved the registers. */
int __sigsetjmp_save(sigjmp_buf env, int savemask);
_Noreturn void siglongjmp(sigjmp_buf env, int val);

int __sigsetjmp_save(sigjmp_buf env, int savemask)
{
	env->saved = savemask;
	if (savemask)
		sigprocmask(SIG_BLOCK, NULL, &env->mask);
	return 0;
}

_Noreturn void siglongjmp(sigjmp_buf env, int val)
{
	if (env->saved)
		sigprocmask(SIG_SETMASK, &env->mask, NULL);
	longjmp(env->regs, val);
}
