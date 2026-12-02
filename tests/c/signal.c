/* SPDX-License-Identifier: BSD-2-Clause */
/* Signals: handlers, masks, sigsuspend, restart semantics, alarm. */
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "test.h"

static volatile sig_atomic_t caught, caught_sig, nested_mask_ok;

static void handler(int sig)
{
	caught++;
	caught_sig = sig;
}

static void mask_checking_handler(int sig)
{
	sigset_t cur;

	sigprocmask(SIG_BLOCK, NULL, &cur);
	/* The signal itself and sa_mask are blocked while we run. */
	nested_mask_ok = sigismember(&cur, sig) && sigismember(&cur, SIGUSR2);
	caught++;
}

static void test_handler(void)
{
	struct sigaction sa = { .sa_handler = handler };

	sigemptyset(&sa.sa_mask);
	sigaction(SIGUSR1, &sa, NULL);
	caught = 0;
	raise(SIGUSR1);
	CHECK(caught == 1 && caught_sig == SIGUSR1,
	    "handler runs and receives the signal number");

	struct sigaction old;
	sigaction(SIGUSR1, NULL, &old);
	CHECK(old.sa_handler == handler, "sigaction reports the installed handler");
}

static void test_mask(void)
{
	struct sigaction sa = { .sa_handler = handler };
	sigset_t set, pending;

	sigemptyset(&sa.sa_mask);
	sigaction(SIGUSR1, &sa, NULL);
	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	sigprocmask(SIG_BLOCK, &set, NULL);
	caught = 0;
	raise(SIGUSR1);
	CHECK(caught == 0, "blocked signal is not delivered");
	sigpending(&pending);
	CHECK(sigismember(&pending, SIGUSR1), "blocked signal is pending");
	sigprocmask(SIG_UNBLOCK, &set, NULL);
	CHECK(caught == 1, "unblocking delivers the pending signal");

	sigfillset(&set);
	sigprocmask(SIG_SETMASK, &set, NULL);
	sigprocmask(SIG_SETMASK, NULL, &set);
	CHECK(!sigismember(&set, SIGKILL) && !sigismember(&set, SIGSTOP),
	    "SIGKILL and SIGSTOP cannot be blocked");
	sigemptyset(&set);
	sigprocmask(SIG_SETMASK, &set, NULL);

	sa.sa_handler = mask_checking_handler;
	sigemptyset(&sa.sa_mask);
	sigaddset(&sa.sa_mask, SIGUSR2);
	sigaction(SIGUSR1, &sa, NULL);
	caught = 0;
	raise(SIGUSR1);
	CHECK(caught == 1 && nested_mask_ok,
	    "signal and sa_mask are blocked during the handler");
	sigprocmask(SIG_SETMASK, NULL, &set);
	CHECK(!sigismember(&set, SIGUSR1) && !sigismember(&set, SIGUSR2),
	    "mask is restored after the handler returns");
}

static void test_ignore(void)
{
	signal(SIGUSR1, SIG_IGN);
	raise(SIGUSR1);
	CHECK(1, "ignored signal is discarded");
	signal(SIGUSR1, SIG_DFL);

	int status;
	pid_t pid = fork();
	if (pid == 0) {
		signal(SIGINT, SIG_IGN);
		execl("/bin/sh", "sh", "-c", "kill -INT $$; exit 7", (char *)NULL);
		_exit(1);
	}
	waitpid(pid, &status, 0);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 7,
	    "ignored signals stay ignored across exec");
}

static void test_sigsuspend(void)
{
	struct sigaction sa = { .sa_handler = handler };
	sigset_t block, wait_mask;

	sigemptyset(&sa.sa_mask);
	sigaction(SIGUSR1, &sa, NULL);
	sigemptyset(&block);
	sigaddset(&block, SIGUSR1);
	sigprocmask(SIG_BLOCK, &block, NULL);

	pid_t parent = getpid();
	pid_t pid = fork();
	if (pid == 0) {
		usleep(50000);
		kill(parent, SIGUSR1);
		_exit(0);
	}
	caught = 0;
	sigemptyset(&wait_mask);
	int r = sigsuspend(&wait_mask);
	CHECK(r == -1 && errno == EINTR && caught == 1,
	    "sigsuspend waits for and delivers the signal");
	sigset_t cur;
	sigprocmask(SIG_BLOCK, NULL, &cur);
	CHECK(sigismember(&cur, SIGUSR1), "sigsuspend restores the old mask");
	sigprocmask(SIG_UNBLOCK, &block, NULL);
	waitpid(pid, NULL, 0);
}

static void test_eintr_restart(void)
{
	int fds[2];
	char c;
	struct sigaction sa = { .sa_handler = handler };

	sigemptyset(&sa.sa_mask);
	pipe(fds);

	/* Without SA_RESTART a blocked read fails with EINTR. */
	sa.sa_flags = 0;
	sigaction(SIGALRM, &sa, NULL);
	caught = 0;
	alarm(1);
	ssize_t n = read(fds[0], &c, 1);
	CHECK(n == -1 && errno == EINTR && caught == 1,
	    "read interrupted by a handler returns EINTR");

	/* With SA_RESTART it resumes and later gets the data. */
	sa.sa_flags = SA_RESTART;
	sigaction(SIGALRM, &sa, NULL);
	pid_t pid = fork();
	if (pid == 0) {
		sleep(2);
		write(fds[1], "x", 1);
		_exit(0);
	}
	caught = 0;
	alarm(1);
	n = read(fds[0], &c, 1);
	CHECK(n == 1 && c == 'x' && caught == 1,
	    "SA_RESTART restarts the interrupted read");
	waitpid(pid, NULL, 0);
	close(fds[0]);
	close(fds[1]);
}

static void test_alarm_and_sleep(void)
{
	struct timespec a, b;

	clock_gettime(CLOCK_MONOTONIC, &a);
	usleep(200000);
	clock_gettime(CLOCK_MONOTONIC, &b);
	long ms = (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000;
	CHECK(ms >= 200 && ms < 400, "usleep(200ms) takes %ld ms", ms);

	CHECK(alarm(5) == 0 && alarm(0) >= 4, "alarm returns time remaining");
}

static sigjmp_buf jb;

static void jump_handler(int sig)
{
	(void)sig;
	siglongjmp(jb, 1);
}

static void test_siglongjmp(void)
{
	signal(SIGUSR2, jump_handler);
	if (sigsetjmp(jb, 1) == 0) {
		raise(SIGUSR2);
		CHECK(0, "siglongjmp out of a handler");
	} else {
		sigset_t cur;
		sigprocmask(SIG_BLOCK, NULL, &cur);
		CHECK(!sigismember(&cur, SIGUSR2),
		    "siglongjmp out of a handler restores the mask");
	}
	signal(SIGUSR2, SIG_DFL);
}

static void test_sigchld(void)
{
	struct sigaction sa = { .sa_handler = handler };
	int status;

	sigemptyset(&sa.sa_mask);
	sigaction(SIGCHLD, &sa, NULL);
	caught = 0;
	pid_t pid = fork();
	if (pid == 0)
		_exit(0);
	waitpid(pid, &status, 0);
	CHECK(caught >= 1 && caught_sig == SIGCHLD,
	    "parent gets SIGCHLD when a child exits");
	signal(SIGCHLD, SIG_DFL);
}

static volatile int timer_hits;
static void count_hit(int sig)
{
	(void)sig;
	timer_hits++;
}

static void test_itimers(void)
{
	struct itimerval v = { .it_interval.tv_usec = 50000,
	    .it_value.tv_usec = 50000 }, cur;
	struct sigaction sa = { .sa_handler = count_hit };
	struct timespec t = { .tv_nsec = 10000000 };

	sigaction(SIGALRM, &sa, NULL);
	timer_hits = 0;
	CHECK(setitimer(ITIMER_REAL, &v, NULL) == 0, "setitimer(ITIMER_REAL)");
	CHECK(getitimer(ITIMER_REAL, &cur) == 0 && cur.it_value.tv_usec > 0 &&
	    cur.it_value.tv_usec <= 50000 && cur.it_interval.tv_usec == 50000,
	    "getitimer reports what is left");
	for (int i = 0; i < 40 && timer_hits < 3; i++)
		nanosleep(&t, NULL);
	CHECK(timer_hits >= 3, "an interval timer fires again and again");
	struct itimerval off = { 0 };
	setitimer(ITIMER_REAL, &off, NULL);
	CHECK(alarm(0) == 0, "and setting it to zero disarms it");

	sigaction(SIGVTALRM, &(struct sigaction){ .sa_handler = count_hit },
	    NULL);
	timer_hits = 0;
	struct itimerval vt = { .it_value.tv_usec = 30000 };
	setitimer(ITIMER_VIRTUAL, &vt, NULL);
	for (volatile unsigned long n = 0; timer_hits == 0 && n < 4000000000UL;
	    n++)
		;
	CHECK(timer_hits == 1, "ITIMER_VIRTUAL counts time spent running");

	struct itimerval bad = { .it_value.tv_usec = 1000000 };
	CHECK(setitimer(ITIMER_REAL, &bad, NULL) < 0, "tv_usec over 999999: EINVAL");
}

static void test_sigwait(void)
{
	sigset_t set, old;
	siginfo_t info;
	struct timespec zero = { 0 }, short_wait = { .tv_nsec = 50000000 };
	int sig = 0;

	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	sigaddset(&set, SIGUSR2);
	sigprocmask(SIG_BLOCK, &set, &old);
	kill(getpid(), SIGUSR2);
	CHECK(sigwait(&set, &sig) == 0 && sig == SIGUSR2,
	    "sigwait takes a pending blocked signal");
	CHECK(sigtimedwait(&set, &info, &zero) < 0 && errno == EAGAIN,
	    "sigtimedwait with nothing pending: EAGAIN");
	CHECK(sigtimedwait(&set, &info, &short_wait) < 0 && errno == EAGAIN,
	    "and after its timeout");
	kill(getpid(), SIGUSR1);
	CHECK(sigwaitinfo(&set, &info) == SIGUSR1 && info.si_signo == SIGUSR1 &&
	    info.si_pid == getpid(), "sigwaitinfo reports who sent it");
	sigprocmask(SIG_SETMASK, &old, NULL);
}

int main(void)
{
	test_handler();
	test_mask();
	test_ignore();
	test_sigsuspend();
	test_eintr_restart();
	test_alarm_and_sleep();
	test_siglongjmp();
	test_sigchld();
	test_itimers();
	test_sigwait();
	return DONE();
}
