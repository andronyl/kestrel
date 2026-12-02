/* SPDX-License-Identifier: BSD-2-Clause */
/* Threads: creation, TLS, synchronisation, signals, fork and exit. */
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test.h"

static __thread int tls_counter = 7;
static __thread char tls_buf[64];

static void *ret_arg(void *arg)
{
	return arg;
}

static void *tls_worker(void *arg)
{
	int n = (int)(intptr_t)arg;

	if (tls_counter != 7 || tls_buf[0])
		return (void *)-1;
	tls_counter += n;
	tls_buf[0] = 'a' + n;
	errno = 100 + n;
	sched_yield();
	return (void *)(intptr_t)(tls_counter * 1000 + tls_buf[0] * 10 +
	    (errno == 100 + n));
}

static void test_basics(void)
{
	pthread_t t[8];
	void *r;
	int ok = 1;

	CHECK(pthread_create(&t[0], NULL, ret_arg, (void *)42) == 0 &&
	    pthread_join(t[0], &r) == 0 && r == (void *)42,
	    "create and join return the result");
	CHECK(pthread_self() != t[0] && pthread_equal(pthread_self(),
	    pthread_self()), "pthread_self");

	errno = 5;
	for (int i = 0; i < 8; i++)
		pthread_create(&t[i], NULL, tls_worker, (void *)(intptr_t)i);
	for (int i = 0; i < 8; i++) {
		pthread_join(t[i], &r);
		ok &= (intptr_t)r == (7 + i) * 1000 + ('a' + i) * 10 + 1;
	}
	CHECK(ok, "each thread has its own __thread variables and errno");
	CHECK(tls_counter == 7 && errno == 5, "the main thread's are untouched");
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static long counter;

static void *adder(void *arg)
{
	for (int i = 0; i < 2000; i++) {
		pthread_mutex_lock(&lock);
		long c = counter;
		if (i % 64 == 0)
			sched_yield();	/* invite a race */
		counter = c + 1;
		pthread_mutex_unlock(&lock);
	}
	return arg;
}

static void test_mutex(void)
{
	pthread_t t[6];
	pthread_mutexattr_t a;
	pthread_mutex_t rec;

	for (int i = 0; i < 6; i++)
		pthread_create(&t[i], NULL, adder, NULL);
	for (int i = 0; i < 6; i++)
		pthread_join(t[i], NULL);
	CHECK(counter == 12000, "a mutex keeps 6 threads' increments: %ld",
	    counter);

	pthread_mutexattr_init(&a);
	pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&rec, &a);
	CHECK(pthread_mutex_lock(&rec) == 0 && pthread_mutex_lock(&rec) == 0 &&
	    pthread_mutex_unlock(&rec) == 0 && pthread_mutex_unlock(&rec) == 0,
	    "recursive mutex");
	pthread_mutexattr_settype(&a, PTHREAD_MUTEX_ERRORCHECK);
	pthread_mutex_init(&rec, &a);
	pthread_mutex_lock(&rec);
	CHECK(pthread_mutex_lock(&rec) == EDEADLK, "error-checking mutex");
	pthread_mutex_unlock(&rec);
	CHECK(pthread_mutex_trylock(&lock) == 0 &&
	    pthread_mutex_trylock(&lock) == EBUSY, "trylock");
	pthread_mutex_unlock(&lock);
}

static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static int queue[16], qlen, produced, consumed;

static void *producer(void *arg)
{
	for (int i = 1; i <= 200; i++) {
		pthread_mutex_lock(&lock);
		while (qlen == 16)
			pthread_cond_wait(&cond, &lock);
		queue[qlen++] = i;
		produced += i;
		pthread_cond_broadcast(&cond);
		pthread_mutex_unlock(&lock);
	}
	return arg;
}

static void *consumer(void *arg)
{
	for (int i = 0; i < 200; i++) {
		pthread_mutex_lock(&lock);
		while (qlen == 0)
			pthread_cond_wait(&cond, &lock);
		consumed += queue[--qlen];
		pthread_cond_broadcast(&cond);
		pthread_mutex_unlock(&lock);
	}
	return arg;
}

static void test_cond(void)
{
	pthread_t p, c;
	struct timespec ts;

	pthread_create(&c, NULL, consumer, NULL);
	pthread_create(&p, NULL, producer, NULL);
	pthread_join(p, NULL);
	pthread_join(c, NULL);
	CHECK(produced == 20100 && consumed == 20100,
	    "condition variables: producer and consumer agree");

	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_nsec += 50000000;
	if (ts.tv_nsec >= 1000000000) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000;
	}
	pthread_mutex_lock(&lock);
	CHECK(pthread_cond_timedwait(&cond, &lock, &ts) == ETIMEDOUT,
	    "timed wait times out");
	pthread_mutex_unlock(&lock);
}

static pthread_once_t once = PTHREAD_ONCE_INIT;
static int once_runs;
static void once_fn(void) { once_runs++; }
static pthread_key_t key;
static int destroyed;
static void dtor(void *v) { destroyed += (int)(intptr_t)v; }

static void *misc_worker(void *arg)
{
	pthread_once(&once, once_fn);
	pthread_setspecific(key, arg);
	return pthread_getspecific(key);
}

static void test_misc(void)
{
	pthread_t t[4];
	void *r;
	int ok = 1;

	pthread_key_create(&key, dtor);
	pthread_setspecific(key, (void *)1000);
	for (int i = 0; i < 4; i++)
		pthread_create(&t[i], NULL, misc_worker, (void *)(intptr_t)(i + 1));
	for (int i = 0; i < 4; i++) {
		pthread_join(t[i], &r);
		ok &= r == (void *)(intptr_t)(i + 1);
	}
	CHECK(once_runs == 1, "pthread_once runs once");
	CHECK(ok && pthread_getspecific(key) == (void *)1000,
	    "thread-specific values are per thread");
	CHECK(destroyed == 1 + 2 + 3 + 4, "and destructors run at exit");

	sem_t s;
	sem_init(&s, 0, 2);
	CHECK(sem_trywait(&s) == 0 && sem_trywait(&s) == 0 &&
	    sem_trywait(&s) < 0 && errno == EAGAIN, "semaphore counts");
	sem_post(&s);
	CHECK(sem_wait(&s) == 0, "sem_post then sem_wait");

	pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
	CHECK(pthread_rwlock_rdlock(&rw) == 0 &&
	    pthread_rwlock_tryrdlock(&rw) == 0 &&
	    pthread_rwlock_trywrlock(&rw) == EBUSY, "rwlock: readers share");
	pthread_rwlock_unlock(&rw);
	pthread_rwlock_unlock(&rw);
	CHECK(pthread_rwlock_trywrlock(&rw) == 0, "and a writer gets it after");
}

/* Streams are locked: lines written by several threads stay whole. */
static FILE *shared_stream;

static void *stdio_worker(void *arg)
{
	int n = (int)(intptr_t)arg;

	for (int i = 0; i < 200; i++)
		fprintf(shared_stream, "thread %d line %03d %s\n", n, i,
		    "abcdefghijklmnopqrstuvwxyz");
	return NULL;
}

static void test_stdio(void)
{
	pthread_t t[4];
	char line[128];
	int lines = 0, whole = 1;

	shared_stream = tmpfile();
	setvbuf(shared_stream, NULL, _IOFBF, 100);	/* split writes often */
	for (int i = 0; i < 4; i++)
		pthread_create(&t[i], NULL, stdio_worker, (void *)(intptr_t)i);
	for (int i = 0; i < 4; i++)
		pthread_join(t[i], NULL);
	rewind(shared_stream);
	while (fgets(line, sizeof(line), shared_stream)) {
		int n, k;
		lines++;
		if (sscanf(line, "thread %d line %d ", &n, &k) != 2 ||
		    !strstr(line, "xyz\n"))
			whole = 0;
	}
	CHECK(lines == 800 && whole, "stdio from several threads");
	flockfile(shared_stream);
	CHECK(ftrylockfile(shared_stream) == 0, "flockfile is recursive");
	funlockfile(shared_stream);
	funlockfile(shared_stream);
	fclose(shared_stream);
}

/* A signal sent to the process goes to the thread waiting for it. */
static void *waiter(void *arg)
{
	sigset_t set;
	int sig = 0;

	(void)arg;
	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	sigwait(&set, &sig);
	return (void *)(intptr_t)sig;
}

static void test_sigwait_thread(void)
{
	sigset_t set, old;
	pthread_t t;
	void *r;

	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	pthread_sigmask(SIG_BLOCK, &set, &old);
	pthread_create(&t, NULL, waiter, NULL);
	usleep(50000);
	kill(getpid(), SIGUSR1);
	pthread_join(t, &r);
	CHECK(r == (void *)SIGUSR1, "sigwait in another thread gets the signal");
	pthread_sigmask(SIG_SETMASK, &old, NULL);
}

static volatile int detached_ran;
static void *detached_fn(void *arg)
{
	detached_ran = 1;
	return arg;
}

static void test_detach(void)
{
	pthread_attr_t a;
	pthread_t t;

	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	int created = 0;
	/* More than fit at once: exited ones must be reclaimed. */
	for (int i = 0; i < 300; i++) {
		if (pthread_create(&t, &a, detached_fn, NULL) == 0)
			created++;
		if (i % 20 == 19)
			usleep(20000);
	}
	usleep(100000);
	CHECK(created == 300 && detached_ran,
	    "300 detached threads run and are reclaimed (%d created)", created);
}

static void *sleeper(void *arg)
{
	(void)arg;
	for (;;)
		pause();
}

static volatile int got_sig;
static volatile pthread_t sig_thread;
static void on_usr1(int sig)
{
	(void)sig;
	got_sig++;
	sig_thread = pthread_self();
}

static void *unblocked(void *arg)
{
	sigset_t none;

	sigemptyset(&none);
	pthread_sigmask(SIG_SETMASK, &none, NULL);
	while (!got_sig)
		usleep(10000);
	return arg;
}

static void test_signals(void)
{
	sigset_t usr1;
	pthread_t t;

	signal(SIGUSR1, on_usr1);
	sigemptyset(&usr1);
	sigaddset(&usr1, SIGUSR1);
	pthread_sigmask(SIG_BLOCK, &usr1, NULL);
	pthread_create(&t, NULL, unblocked, NULL);
	usleep(20000);
	kill(getpid(), SIGUSR1);
	pthread_join(t, NULL);
	CHECK(got_sig == 1 && sig_thread == t,
	    "a process signal goes to the thread that does not block it");
	pthread_sigmask(SIG_UNBLOCK, &usr1, NULL);

	got_sig = 0;
	pthread_create(&t, NULL, unblocked, NULL);
	pthread_kill(t, SIGUSR1);
	pthread_join(t, NULL);
	CHECK(got_sig == 1 && sig_thread == t, "pthread_kill targets a thread");
}

static void test_process(void)
{
	int status;
	pid_t pid = fork();

	if (pid == 0) {
		pthread_t t;
		for (int i = 0; i < 4; i++)
			pthread_create(&t, NULL, sleeper, NULL);
		exit(7);	/* must end the sleeping threads too */
	}
	CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) &&
	    WEXITSTATUS(status) == 7, "exit() from main ends all threads");

	pid = fork();
	if (pid == 0) {
		pthread_t t;
		pthread_create(&t, NULL, sleeper, NULL);
		pthread_create(&t, NULL, sleeper, NULL);
		*(volatile int *)0 = 1;		/* a fatal signal */
		_exit(0);
	}
	CHECK(waitpid(pid, &status, 0) == pid && WIFSIGNALED(status) &&
	    WTERMSIG(status) == SIGSEGV, "a fatal signal ends all threads");

	pid = fork();
	if (pid == 0) {
		pthread_t t;
		pthread_create(&t, NULL, sleeper, NULL);
		pthread_exit(NULL);	/* the process lives on in t */
	}
	usleep(50000);
	CHECK(waitpid(pid, &status, WNOHANG) == 0,
	    "the process outlives its first thread");
	kill(pid, SIGTERM);
	CHECK(waitpid(pid, &status, 0) == pid && WIFSIGNALED(status),
	    "and ends on a signal");

	pid = fork();
	if (pid == 0) {
		pthread_t t;
		pthread_create(&t, NULL, sleeper, NULL);
		pid_t c = fork();	/* only the calling thread is copied */
		if (c == 0)
			_exit(3);
		int st;
		waitpid(c, &st, 0);
		_exit(WEXITSTATUS(st) == 3 ? 0 : 1);
	}
	CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) &&
	    WEXITSTATUS(status) == 0, "fork in a threaded process");

	pid = fork();
	if (pid == 0) {
		pthread_t t;
		pthread_create(&t, NULL, sleeper, NULL);
		execl("/bin/sh", "sh", "-c", "exit 9", (char *)NULL);
		_exit(1);
	}
	CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) &&
	    WEXITSTATUS(status) == 9, "exec from a threaded process");
}

static void *exec_thread(void *arg)
{
	(void)arg;
	execl("/bin/sh", "sh", "-c", "exit 11", (char *)NULL);
	return NULL;
}

static void test_exec_other(void)
{
	int status;
	pid_t pid = fork();

	if (pid == 0) {
		pthread_t t;
		pthread_create(&t, NULL, exec_thread, NULL);
		for (;;)
			pause();
	}
	CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) &&
	    WEXITSTATUS(status) == 11,
	    "exec from a second thread keeps the process id");
}

int main(void)
{
	test_basics();
	test_mutex();
	test_cond();
	test_misc();
	test_stdio();
	test_sigwait_thread();
	test_detach();
	test_signals();
	test_process();
	test_exec_other();
	return DONE();
}
