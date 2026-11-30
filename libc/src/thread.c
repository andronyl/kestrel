/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Threads: thread-local storage, creation, exit, joining, and
 * thread-specific data.
 *
 * Every thread, the first included, has a thread control block (struct
 * __pthread) at its thread pointer, with its copy of the program's TLS
 * block just below it (the i386 "variant II" layout).  A new thread's
 * stack, TLS block and control block come from one mapping:
 *
 *   [ guard page | stack ... | TLS block | control block ]
 *
 * The kernel zeroes exit_word when the thread has finished with its
 * stack, and wakes anyone waiting on it; that is how pthread_join()
 * knows the mapping may be freed.
 */
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "internal.h"
#include "pthread_impl.h"

#define DEFAULT_STACK	(2u << 20)
#define PAGE		4096u
#define PT_TLS		7
#define AT_PHDR		3
#define AT_PHNUM	5
#define AT_RANDOM	25

struct phdr {
	uint32_t p_type, p_offset, p_vaddr, p_paddr;
	uint32_t p_filesz, p_memsz, p_flags, p_align;
};

/* The program's TLS segment: what each thread's block starts as. */
static const void *tls_image;
static size_t tls_filesz, tls_memsz, tls_align = 4;
static size_t tls_size;			/* memsz rounded up to its alignment */

static struct __pthread *main_thread;
static volatile int list_lock;
static struct __pthread *dead_list;	/* exited detached threads */
static uintptr_t stack_guard;

/* Before TLS exists errno does not either: use the raw system calls. */
static void *raw_mmap(size_t len)
{
	long r = __syscall6(SYS_mmap, 0, (long)len, PROT_READ | PROT_WRITE,
	    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	return (unsigned long)r > -4096UL ? NULL : (void *)r;
}

static size_t tcb_offset(void)
{
	size_t align = tls_align > 16 ? tls_align : 16;

	return (tls_size + align - 1) & ~(align - 1);
}

/* Lay out a TLS block and control block at the top of [base, base+len). */
static struct __pthread *setup_tcb(char *base, size_t len)
{
	size_t align = tls_align > 16 ? tls_align : 16;
	uintptr_t tp = (uintptr_t)base + len - sizeof(struct __pthread);
	struct __pthread *t;

	tp &= ~(uintptr_t)(align - 1);
	t = (struct __pthread *)tp;
	t->self = t->self2 = t;
	t->stack_guard = stack_guard;
	if (tls_memsz) {
		char *block = (char *)tp - tls_size;
		memcpy(block, tls_image, tls_filesz);
		memset(block + tls_filesz, 0, tls_memsz - tls_filesz);
	}
	return t;
}

static size_t tcb_area(void)
{
	return (tcb_offset() + sizeof(struct __pthread) + 2 * 64 + PAGE - 1) &
	    ~(PAGE - 1);
}

/* Called first thing at startup, with the auxiliary vector. */
void __init_tls(uintptr_t *auxv)
{
	const struct phdr *ph = NULL;
	unsigned phnum = 0;

	for (; auxv[0]; auxv += 2) {
		if (auxv[0] == AT_PHDR)
			ph = (const void *)auxv[1];
		else if (auxv[0] == AT_PHNUM)
			phnum = auxv[1];
		else if (auxv[0] == AT_RANDOM)
			memcpy(&stack_guard, (void *)auxv[1], sizeof(stack_guard));
	}
	stack_guard &= ~(uintptr_t)0xff;	/* a NUL stops string overruns */
	for (unsigned i = 0; ph && i < phnum; i++) {
		if (ph[i].p_type == PT_TLS) {
			tls_image = (const void *)ph[i].p_vaddr;
			tls_filesz = ph[i].p_filesz;
			tls_memsz = ph[i].p_memsz;
			if (ph[i].p_align > tls_align)
				tls_align = ph[i].p_align;
		}
	}
	tls_size = (tls_memsz + tls_align - 1) & ~(tls_align - 1);

	size_t len = tcb_area();
	char *base = raw_mmap(len);
	if (!base)
		__syscall1(SYS_exit, 127 << 8);
	main_thread = setup_tcb(base, len);
	main_thread->tid = __syscall0(SYS_gettid);
	main_thread->exit_word = main_thread->tid;
	main_thread->state = T_JOINABLE;

	long sel = __syscall1(SYS_set_tls, (long)main_thread);
	__asm__ volatile("movw %w0, %%gs" : : "r"(sel));
}

int *__errno_location(void)
{
	return &__self()->errno_val;
}

pthread_t pthread_self(void)
{
	return __self();
}

int pthread_equal(pthread_t a, pthread_t b)
{
	return a == b;
}

/* Free the mappings of detached threads that have finished exiting. */
static void reclaim(void)
{
	struct __pthread **pp, *t;

	__lock(&list_lock);
	for (pp = &dead_list; (t = *pp);) {
		if (t->exit_word == 0) {
			*pp = t->dead_next;
			munmap(t->map, t->map_size);
		} else {
			pp = &t->dead_next;
		}
	}
	__unlock(&list_lock);
}

/* arch.S */
int __thread_spawn(void *stack, struct __pthread *tp, volatile int *exit);

_Noreturn void __thread_main(void);
_Noreturn void __thread_main(void)
{
	struct __pthread *t = __self();

	t->tid = __syscall0(SYS_gettid);
	pthread_exit(t->start(t->arg));
}

int pthread_create(pthread_t *restrict res, const pthread_attr_t *restrict attr,
    void *(*start)(void *), void *restrict arg)
{
	size_t stack = DEFAULT_STACK, guard = PAGE, area = tcb_area();
	bool detached = false;
	void *user_stack = NULL;
	char *map;

	reclaim();
	if (attr) {
		if (attr->__stacksize)
			stack = (attr->__stacksize + PAGE - 1) & ~(PAGE - 1);
		guard = (attr->__guardsize + PAGE - 1) & ~(PAGE - 1);
		detached = attr->__detach == PTHREAD_CREATE_DETACHED;
		user_stack = attr->__stackaddr;
	}
	if (user_stack)
		stack = guard = 0;

	size_t len = guard + stack + area;
	map = mmap(NULL, len, PROT_READ | PROT_WRITE,
	    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (map == MAP_FAILED)
		return EAGAIN;
	if (guard)
		mprotect(map, guard, PROT_NONE);

	struct __pthread *t = setup_tcb(map + guard + stack, area);
	t->map = map;
	t->map_size = len;
	t->start = start;
	t->arg = arg;
	t->state = detached ? T_DETACHED : T_JOINABLE;
	t->exit_word = 1;
	t->multiple_threads = 1;
	__self()->multiple_threads = 1;

	uintptr_t top;
	if (user_stack) {
		t->stack = user_stack;
		t->stack_size = attr->__stacksize;
		top = (uintptr_t)user_stack + attr->__stacksize;
	} else {
		t->stack = map + guard;
		t->stack_size = stack;
		top = (uintptr_t)(map + guard + stack);
	}
	top &= ~(uintptr_t)15;

	int tid = __thread_spawn((void *)top, t, &t->exit_word);
	if (tid < 0) {
		munmap(map, len);
		return -tid;
	}
	t->tid = tid;
	*res = t;
	return 0;
}

_Noreturn void pthread_exit(void *result)
{
	struct __pthread *t = __self();

	/* Cleanup handlers, then thread-specific data destructors. */
	while (t->cleanup) {
		struct __ptcleanup *c = t->cleanup;
		t->cleanup = c->__next;
		c->__fn(c->__arg);
	}
	__run_key_destructors(t);
	t->result = result;

	int old = __sync_val_compare_and_swap(&t->state, T_JOINABLE, T_EXITING);
	if (old == T_DETACHED && t->map) {
		__lock(&list_lock);
		t->dead_next = dead_list;
		dead_list = t;
		__unlock(&list_lock);
	}
	__syscall0(SYS_thread_exit);
	__builtin_unreachable();
}

static void wait_exit(struct __pthread *t)
{
	int v;

	while ((v = t->exit_word) != 0)
		__futex_wait(&t->exit_word, v, NULL);
}

int pthread_join(pthread_t t, void **result)
{
	if (t == __self())
		return EDEADLK;
	if (t->state == T_DETACHED)
		return EINVAL;
	wait_exit(t);
	if (result)
		*result = t->result;
	if (t->map)
		munmap(t->map, t->map_size);
	return 0;
}

int pthread_detach(pthread_t t)
{
	int old = __sync_val_compare_and_swap(&t->state, T_JOINABLE,
	    T_DETACHED);

	if (old == T_DETACHED)
		return EINVAL;
	if (old == T_EXITING) {
		/* Already on its way out: nobody else will free it. */
		wait_exit(t);
		if (t->map)
			munmap(t->map, t->map_size);
	}
	return 0;
}

/* Thread-specific data */

static struct {
	bool	used;
	void	(*dtor)(void *);
} keys[PTHREAD_KEYS_MAX];
static volatile int keys_lock;

int pthread_key_create(pthread_key_t *key, void (*dtor)(void *))
{
	__lock(&keys_lock);
	for (unsigned k = 0; k < PTHREAD_KEYS_MAX; k++) {
		if (!keys[k].used) {
			keys[k].used = true;
			keys[k].dtor = dtor;
			__unlock(&keys_lock);
			/* A reused key must not show a stale value here. */
			__self()->specific[k] = NULL;
			*key = k;
			return 0;
		}
	}
	__unlock(&keys_lock);
	return EAGAIN;
}

int pthread_key_delete(pthread_key_t key)
{
	if (key >= PTHREAD_KEYS_MAX || !keys[key].used)
		return EINVAL;
	keys[key].used = false;
	keys[key].dtor = NULL;
	return 0;
}

void *pthread_getspecific(pthread_key_t key)
{
	return key < PTHREAD_KEYS_MAX ? __self()->specific[key] : NULL;
}

int pthread_setspecific(pthread_key_t key, const void *value)
{
	if (key >= PTHREAD_KEYS_MAX || !keys[key].used)
		return EINVAL;
	__self()->specific[key] = (void *)value;
	return 0;
}

void __run_key_destructors(struct __pthread *t)
{
	for (int round = 0; round < PTHREAD_DESTRUCTOR_ITERATIONS; round++) {
		bool any = false;
		for (unsigned k = 0; k < PTHREAD_KEYS_MAX; k++) {
			void *v = t->specific[k];
			void (*dtor)(void *) = keys[k].dtor;
			if (!v || !keys[k].used || !dtor)
				continue;
			t->specific[k] = NULL;
			dtor(v);
			any = true;
		}
		if (!any)
			break;
	}
}

/* Once */

int pthread_once(pthread_once_t *once, void (*fn)(void))
{
	volatile int *s = once;

	for (;;) {
		int v = __sync_val_compare_and_swap(s, 0, 1);
		if (v == 2)
			return 0;
		if (v == 0) {
			fn();
			__atomic_store_n(s, 2, __ATOMIC_RELEASE);
			__futex_wake(s, INT_MAX);
			return 0;
		}
		__futex_wait(s, 1, NULL);
	}
}

/* Cleanup handlers */

void __pthread_cleanup_push(struct __ptcleanup *c, void (*fn)(void *),
    void *arg)
{
	struct __pthread *t = __self();

	c->__fn = fn;
	c->__arg = arg;
	c->__next = t->cleanup;
	t->cleanup = c;
}

void __pthread_cleanup_pop(struct __ptcleanup *c, int run)
{
	__self()->cleanup = c->__next;
	if (run)
		c->__fn(c->__arg);
}

/*
 * Cancellation.  Requests are acted on only at pthread_testcancel():
 * system calls are not cancellation points here.
 */
int pthread_cancel(pthread_t t)
{
	t->canceled = 1;
	return 0;
}

void pthread_testcancel(void)
{
	struct __pthread *t = __self();

	if (t->canceled && t->cancel_state == PTHREAD_CANCEL_ENABLE)
		pthread_exit(PTHREAD_CANCELED);
}

int pthread_setcancelstate(int state, int *old)
{
	if (state != PTHREAD_CANCEL_ENABLE && state != PTHREAD_CANCEL_DISABLE)
		return EINVAL;
	if (old)
		*old = __self()->cancel_state;
	__self()->cancel_state = state;
	return 0;
}

int pthread_setcanceltype(int type, int *old)
{
	if (type != PTHREAD_CANCEL_DEFERRED &&
	    type != PTHREAD_CANCEL_ASYNCHRONOUS)
		return EINVAL;
	if (old)
		*old = PTHREAD_CANCEL_DEFERRED;
	return 0;
}

/* Signals */

int pthread_kill(pthread_t t, int sig)
{
	long r = __syscall3(SYS_tgkill, getpid(), t->tid, sig);

	return r < 0 ? (int)-r : 0;
}

int pthread_sigmask(int how, const sigset_t *restrict set,
    sigset_t *restrict old)
{
	return sigprocmask(how, set, old) < 0 ? errno : 0;
}

/* fork() handlers */

#define MAX_ATFORK	32
static struct {
	void (*prepare)(void), (*parent)(void), (*child)(void);
} atfork[MAX_ATFORK];
static int natfork;

int pthread_atfork(void (*prepare)(void), void (*parent)(void),
    void (*child)(void))
{
	if (natfork == MAX_ATFORK)
		return ENOMEM;
	atfork[natfork].prepare = prepare;
	atfork[natfork].parent = parent;
	atfork[natfork].child = child;
	natfork++;
	return 0;
}

/*
 * fork() from a threaded process: run the handlers, and hold libc's own
 * locks across the fork so that the child does not inherit one held by
 * a thread that does not exist there.
 */
pid_t fork(void)
{
	for (int i = natfork - 1; i >= 0; i--)
		if (atfork[i].prepare)
			atfork[i].prepare();
	__lock(&__malloc_lock);
	__lock(&list_lock);
	pid_t pid = __syscall_ret(__syscall0(SYS_fork));
	__unlock(&list_lock);
	__unlock(&__malloc_lock);
	if (pid == 0) {
		struct __pthread *t = __self();
		t->tid = __syscall0(SYS_gettid);
		t->exit_word = t->tid;
		t->multiple_threads = 0;
		dead_list = NULL;	/* those mappings were not copied in use */
	}
	for (int i = 0; i < natfork; i++) {
		void (*fn)(void) = pid == 0 ? atfork[i].child : atfork[i].parent;
		if (fn)
			fn();
	}
	return pid;
}

/* Scheduling: one policy, no priorities. */

int pthread_getschedparam(pthread_t t, int *restrict policy,
    struct sched_param *restrict param)
{
	(void)t;
	*policy = SCHED_OTHER;
	param->sched_priority = 0;
	return 0;
}

int pthread_setschedparam(pthread_t t, int policy,
    const struct sched_param *param)
{
	(void)t;
	return policy == SCHED_OTHER && param->sched_priority == 0 ? 0 :
	    ENOTSUP;
}

int pthread_setschedprio(pthread_t t, int prio)
{
	(void)t;
	return prio == 0 ? 0 : ENOTSUP;
}

int pthread_getconcurrency(void)
{
	return 0;
}

int pthread_setconcurrency(int level)
{
	return level < 0 ? EINVAL : 0;
}

int pthread_getcpuclockid(pthread_t t, clockid_t *clk)
{
	(void)t;
	*clk = CLOCK_PROCESS_CPUTIME_ID;
	return 0;
}

int pthread_setname_np(pthread_t t, const char *name)
{
	if (strlen(name) >= sizeof(t->name))
		return ERANGE;
	strcpy(t->name, name);
	return 0;
}

int pthread_getname_np(pthread_t t, char *name, size_t len)
{
	if (strlen(t->name) >= len)
		return ERANGE;
	strcpy(name, t->name);
	return 0;
}

/* Attributes */

int pthread_attr_init(pthread_attr_t *a)
{
	memset(a, 0, sizeof(*a));
	a->__stacksize = DEFAULT_STACK;
	a->__guardsize = PAGE;
	return 0;
}

int pthread_attr_destroy(pthread_attr_t *a)
{
	(void)a;
	return 0;
}

int pthread_attr_getdetachstate(const pthread_attr_t *a, int *s)
{
	*s = a->__detach;
	return 0;
}

int pthread_attr_setdetachstate(pthread_attr_t *a, int s)
{
	if (s != PTHREAD_CREATE_JOINABLE && s != PTHREAD_CREATE_DETACHED)
		return EINVAL;
	a->__detach = s;
	return 0;
}

int pthread_attr_getstacksize(const pthread_attr_t *restrict a,
    size_t *restrict size)
{
	*size = a->__stacksize;
	return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *a, size_t size)
{
	if (size < PTHREAD_STACK_MIN)
		return EINVAL;
	a->__stacksize = size;
	return 0;
}

int pthread_attr_getstack(const pthread_attr_t *restrict a,
    void **restrict addr, size_t *restrict size)
{
	*addr = a->__stackaddr;
	*size = a->__stacksize;
	return 0;
}

int pthread_attr_setstack(pthread_attr_t *a, void *addr, size_t size)
{
	if (size < PTHREAD_STACK_MIN)
		return EINVAL;
	a->__stackaddr = addr;
	a->__stacksize = size;
	return 0;
}

int pthread_attr_getguardsize(const pthread_attr_t *restrict a,
    size_t *restrict size)
{
	*size = a->__guardsize;
	return 0;
}

int pthread_attr_setguardsize(pthread_attr_t *a, size_t size)
{
	a->__guardsize = size;
	return 0;
}

int pthread_attr_getinheritsched(const pthread_attr_t *restrict a,
    int *restrict v)
{
	*v = a->__inherit;
	return 0;
}

int pthread_attr_setinheritsched(pthread_attr_t *a, int v)
{
	a->__inherit = v;
	return 0;
}

int pthread_attr_getschedpolicy(const pthread_attr_t *restrict a,
    int *restrict v)
{
	*v = a->__policy;
	return 0;
}

int pthread_attr_setschedpolicy(pthread_attr_t *a, int v)
{
	if (v != SCHED_OTHER)
		return ENOTSUP;
	a->__policy = v;
	return 0;
}

int pthread_attr_getschedparam(const pthread_attr_t *restrict a,
    struct sched_param *restrict p)
{
	p->sched_priority = a->__priority;
	return 0;
}

int pthread_attr_setschedparam(pthread_attr_t *restrict a,
    const struct sched_param *restrict p)
{
	a->__priority = p->sched_priority;
	return 0;
}

int pthread_attr_getscope(const pthread_attr_t *restrict a, int *restrict v)
{
	(void)a;
	*v = PTHREAD_SCOPE_SYSTEM;
	return 0;
}

int pthread_attr_setscope(pthread_attr_t *a, int v)
{
	(void)a;
	return v == PTHREAD_SCOPE_SYSTEM ? 0 : ENOTSUP;
}

int pthread_getattr_np(pthread_t t, pthread_attr_t *a)
{
	pthread_attr_init(a);
	a->__detach = t->state == T_DETACHED;
	a->__stackaddr = t->stack;
	a->__stacksize = t->stack_size;
	if (t == main_thread) {
		/* The main stack ends at the kernel's stack top. */
		a->__stacksize = 8u << 20;
		a->__stackaddr = (void *)(0xbfff0000u - a->__stacksize);
	}
	return 0;
}
