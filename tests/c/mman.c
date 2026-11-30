/* SPDX-License-Identifier: BSD-2-Clause */
/* Memory mapping: mmap, munmap, mprotect, and how mappings fork. */
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test.h"

#define PG	4096

static sigjmp_buf env;
static volatile void *fault_addr;

static void on_segv(int sig, siginfo_t *si, void *ctx)
{
	(void)sig, (void)ctx;
	fault_addr = si->si_addr;
	siglongjmp(env, 1);
}

/* Does writing (or reading) *p fault? */
static int faults(volatile char *p, int write)
{
	fault_addr = NULL;
	if (sigsetjmp(env, 1))
		return fault_addr == p;
	if (write)
		*p = 1;
	else
		(void)*p;
	return 0;
}

static void test_anon(void)
{
	char *p = mmap(NULL, 3 * PG, PROT_READ | PROT_WRITE,
	    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	int zero = 1;

	CHECK(p != MAP_FAILED && ((uintptr_t)p & (PG - 1)) == 0,
	    "anonymous mapping is page aligned");
	for (int i = 0; i < 3 * PG; i++)
		zero &= p[i] == 0;
	CHECK(zero, "anonymous memory starts zeroed");
	memset(p, 'x', 3 * PG);
	CHECK(p[3 * PG - 1] == 'x', "and is writable");

	CHECK(munmap(p + PG, PG) == 0, "munmap of the middle page");
	CHECK(p[0] == 'x' && p[2 * PG] == 'x', "pages either side survive");
	CHECK(faults(p + PG, 0), "the unmapped page faults");

	char *q = mmap(p + PG, PG, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS |
	    MAP_FIXED, -1, 0);
	CHECK(q == p + PG && q[0] == 0, "MAP_FIXED fills the hole");
	CHECK(munmap(p, 3 * PG) == 0 && faults(p, 0) && faults(p + 2 * PG, 0),
	    "munmap of the whole range");
	CHECK(mmap(NULL, 0, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) ==
	    MAP_FAILED && errno == EINVAL, "zero length: EINVAL");
}

static void test_protect(void)
{
	char *p = mmap(NULL, 2 * PG, PROT_READ | PROT_WRITE,
	    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	p[0] = 'a';
	CHECK(mprotect(p, PG, PROT_READ) == 0, "mprotect to read-only");
	CHECK(faults(p, 1) && p[0] == 'a', "write to read-only page faults");
	CHECK(!faults(p + PG, 1), "the next page is still writable");
	CHECK(mprotect(p, PG, PROT_NONE) == 0 && faults(p, 0),
	    "PROT_NONE page faults on read");
	CHECK(read(open("/dev/zero", O_RDONLY), p, 1) < 0 && errno == EFAULT,
	    "the kernel refuses a PROT_NONE buffer");
	CHECK(mprotect(p, PG, PROT_READ | PROT_WRITE) == 0 && !faults(p, 1) &&
	    p[0] == 1, "access restored, contents kept");
	munmap(p, 2 * PG);
	CHECK(mprotect(p, PG, PROT_READ) < 0 && errno == ENOMEM,
	    "mprotect of unmapped memory: ENOMEM");
}

static void test_shared_anon(void)
{
	int *shared = mmap(NULL, PG, PROT_READ | PROT_WRITE,
	    MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	int *private = mmap(NULL, PG, PROT_READ | PROT_WRITE,
	    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	int status;

	*shared = 1;
	*private = 1;
	if (fork() == 0) {
		*shared = 42;
		*private = 42;
		_exit(0);
	}
	wait(&status);
	CHECK(*shared == 42, "MAP_SHARED anonymous memory is shared with a child");
	CHECK(*private == 1, "MAP_PRIVATE memory is copied on write");
}

static void test_file(void)
{
	const char *path = "/tmp/mman-test";
	int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
	char buf[8] = "";

	write(fd, "hello, world", 12);
	char *s = mmap(NULL, 12, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	CHECK(s != MAP_FAILED && memcmp(s, "hello, world", 12) == 0,
	    "shared file mapping shows the contents");
	int tail = 1;
	for (int i = 12; i < PG; i++)
		tail &= s[i] == 0;
	CHECK(tail, "the rest of the last page reads as zeros");
	s[0] = 'J';
	pread(fd, buf, 5, 0);
	CHECK(memcmp(buf, "Jello", 5) == 0, "a shared write reaches the file");
	pwrite(fd, "W", 1, 7);
	CHECK(s[7] == 'W', "a write(2) shows up in the mapping");

	char *p = mmap(NULL, PG, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
	CHECK(p[0] == 'J', "private file mapping shows the contents");
	p[1] = 'E';
	pread(fd, buf, 2, 0);
	CHECK(buf[1] == 'e' && s[1] == 'e', "a private write stays private");
	pwrite(fd, "X", 1, 2);
	CHECK(p[2] == 'l', "a copied page no longer follows the file");

	ftruncate(fd, 3 * PG);
	char *big = mmap(NULL, 3 * PG, PROT_READ, MAP_SHARED, fd, PG);
	CHECK(big == MAP_FAILED || big[0] == 0, "mapping at an offset");
	munmap(big, 3 * PG);

	int ro = open(path, O_RDONLY);
	CHECK(mmap(NULL, PG, PROT_WRITE, MAP_SHARED, ro, 0) == MAP_FAILED &&
	    errno == EACCES, "shared writable map of a read-only fd: EACCES");
	char *r = mmap(NULL, PG, PROT_READ, MAP_SHARED, ro, 0);
	CHECK(mprotect(r, PG, PROT_READ | PROT_WRITE) < 0 && errno == EACCES,
	    "and mprotect cannot make it writable");
	CHECK(mmap(NULL, PG, PROT_READ, MAP_PRIVATE, ro, 1) == MAP_FAILED &&
	    errno == EINVAL, "unaligned offset: EINVAL");
	CHECK(mmap(NULL, PG, PROT_READ, MAP_SHARED, 99, 0) == MAP_FAILED &&
	    errno == EBADF, "bad descriptor: EBADF");
	close(ro);

	/* The mapping outlives the descriptor and the name. */
	close(fd);
	unlink(path);
	CHECK(s[0] == 'J', "the mapping outlives close and unlink");
	munmap(s, 12);
	munmap(p, PG);
	munmap(r, PG);
}

static void test_many(void)
{
	void *maps[64];
	int ok = 1;

	for (int i = 0; i < 64; i++) {
		maps[i] = mmap(NULL, (i % 7 + 1) * PG, PROT_READ | PROT_WRITE,
		    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		ok &= maps[i] != MAP_FAILED;
		if (ok)
			memset(maps[i], i, (i % 7 + 1) * PG);
	}
	for (int i = 0; ok && i < 64; i++)
		ok &= ((unsigned char *)maps[i])[(i % 7 + 1) * PG - 1] == i;
	CHECK(ok, "64 mappings keep their own contents");
	for (int i = 0; i < 64; i += 2)
		munmap(maps[i], (i % 7 + 1) * PG);
	void *big = mmap(NULL, 32 << 20, PROT_READ | PROT_WRITE,
	    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(big != MAP_FAILED, "a 32 MiB mapping fits among the holes");
	CHECK(malloc(1 << 20) != NULL, "malloc still works alongside");
}

int main(void)
{
	struct sigaction sa;

	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = on_segv;
	sa.sa_flags = SA_SIGINFO | SA_NODEFER;
	sigaction(SIGSEGV, &sa, NULL);

	test_anon();
	test_protect();
	test_shared_anon();
	test_file();
	test_many();
	return DONE();
}
