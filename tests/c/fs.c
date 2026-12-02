/* SPDX-License-Identifier: BSD-2-Clause */
/* File system: open flags, I/O, links, rename, directories, permissions. */
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <stdlib.h>
#include <sys/inotify.h>
#include <sys/statfs.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test.h"

#define MIN_(a, b)	((a) < (b) ? (a) : (b))

#define DIR_	"/tmp/fstest"

static void test_open_flags(void)
{
	int fd = open(DIR_ "/a", O_WRONLY | O_CREAT | O_EXCL, 0644);

	CHECK(fd >= 0, "O_CREAT|O_EXCL creates a new file");
	CHECK(write(fd, "hello", 5) == 5, "write 5 bytes");
	close(fd);
	CHECK(open(DIR_ "/a", O_WRONLY | O_CREAT | O_EXCL, 0644) < 0 &&
	    errno == EEXIST, "O_EXCL on an existing file: EEXIST");
	CHECK(open(DIR_ "/missing", O_RDONLY) < 0 && errno == ENOENT,
	    "opening a missing file: ENOENT");

	fd = open(DIR_ "/a", O_WRONLY | O_APPEND);
	write(fd, " world", 6);
	close(fd);

	char buf[32] = { 0 };
	fd = open(DIR_ "/a", O_RDONLY);
	CHECK(read(fd, buf, sizeof(buf)) == 11 && strcmp(buf, "hello world") == 0,
	    "O_APPEND writes at the end");
	CHECK(read(fd, buf, sizeof(buf)) == 0, "read at end of file returns 0");
	CHECK(write(fd, "x", 1) < 0 && errno == EBADF,
	    "writing a read-only descriptor: EBADF");
	CHECK(lseek(fd, 6, SEEK_SET) == 6 && read(fd, buf, 5) == 5 &&
	    memcmp(buf, "world", 5) == 0, "lseek then read");
	CHECK(lseek(fd, -1, SEEK_END) == 10, "SEEK_END is relative to the size");
	close(fd);

	fd = open(DIR_ "/a", O_RDWR | O_TRUNC);
	struct stat st;
	fstat(fd, &st);
	CHECK(st.st_size == 0, "O_TRUNC empties the file");
	/* Writing past the end leaves a hole that reads as zeros. */
	lseek(fd, 100, SEEK_SET);
	write(fd, "z", 1);
	fstat(fd, &st);
	lseek(fd, 50, SEEK_SET);
	buf[0] = 1;
	read(fd, buf, 1);
	CHECK(st.st_size == 101 && buf[0] == 0, "holes read back as zeros");
	CHECK(ftruncate(fd, 10) == 0 && fstat(fd, &st) == 0 && st.st_size == 10,
	    "ftruncate shrinks");
	close(fd);

	CHECK(open(DIR_, O_WRONLY) < 0 && errno == EISDIR,
	    "opening a directory for writing: EISDIR");
	CHECK(open(DIR_ "/a", O_RDONLY | O_DIRECTORY) < 0 && errno == ENOTDIR,
	    "O_DIRECTORY on a file: ENOTDIR");
	CHECK(open(DIR_ "/a/x", O_RDONLY) < 0 && errno == ENOTDIR,
	    "path through a file: ENOTDIR");
}

/*
 * Grow a file in uneven steps and read it back: exercises tmpfs buffer
 * growth, and with it the kernel allocator's in-place reallocation.
 */
static void test_large_file(void)
{
	const size_t total = 1 << 20;
	char buf[1000];
	int fd = open(DIR_ "/large", O_RDWR | O_CREAT | O_TRUNC, 0644);
	int ok = fd >= 0;

	for (size_t off = 0; ok && off < total; off += sizeof(buf)) {
		size_t n = MIN_(sizeof(buf), total - off);
		for (size_t i = 0; i < n; i++)
			buf[i] = (char)((off + i) * 7 + ((off + i) >> 9));
		ok = write(fd, buf, n) == (ssize_t)n;
	}
	lseek(fd, 0, SEEK_SET);
	size_t got = 0;
	ssize_t r;
	while (ok && (r = read(fd, buf, sizeof(buf))) > 0) {
		for (ssize_t i = 0; i < r; i++, got++)
			if (buf[i] != (char)(got * 7 + (got >> 9)))
				ok = 0;
	}
	close(fd);
	unlink(DIR_ "/large");
	CHECK(ok && got == total, "1 MiB file written in pieces reads back intact");
}

static void test_dup(void)
{
	int fd = open(DIR_ "/a", O_RDONLY);
	int fd2 = dup(fd);
	char c;

	CHECK(fd2 > fd, "dup returns a new descriptor");
	lseek(fd, 3, SEEK_SET);
	CHECK(lseek(fd2, 0, SEEK_CUR) == 3, "dup'd descriptors share the offset");
	CHECK(dup2(fd, 20) == 20 && read(20, &c, 1) == 1,
	    "dup2 onto a chosen number");
	CHECK(fcntl(fd, F_GETFD) == 0, "FD_CLOEXEC is off by default");
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	CHECK(fcntl(fd, F_GETFD) == FD_CLOEXEC, "F_SETFD sets FD_CLOEXEC");
	CHECK(fcntl(fd2, F_GETFD) == 0, "FD_CLOEXEC is per descriptor");
	CHECK(fcntl(fd, F_DUPFD, 30) == 30, "F_DUPFD finds the lowest >= arg");
	CHECK((fcntl(fd, F_GETFL) & O_ACCMODE) == O_RDONLY, "F_GETFL access mode");

	/* Close-on-exec descriptors are gone in the new image. */
	int status;
	pid_t pid = fork();
	if (pid == 0) {
		char arg[16];
		snprintf(arg, sizeof(arg), "%d", fd);
		/* Duplicating a closed descriptor makes the shell fail. */
		execl("/bin/sh", "sh", "-c", "exec 2>/dev/null; : <&$0", arg,
		    (char *)NULL);
		_exit(9);
	}
	waitpid(pid, &status, 0);
	CHECK(WEXITSTATUS(status) != 0, "FD_CLOEXEC descriptor closed by exec");
	pid = fork();
	if (pid == 0) {
		char arg[16];
		snprintf(arg, sizeof(arg), "%d", fd2);
		execl("/bin/sh", "sh", "-c", ": <&$0", arg, (char *)NULL);
		_exit(9);
	}
	waitpid(pid, &status, 0);
	CHECK(WEXITSTATUS(status) == 0, "other descriptors survive exec");
	close(fd);
	close(fd2);
	close(20);
	close(30);
}

static void test_links(void)
{
	struct stat st, st2;

	CHECK(link(DIR_ "/a", DIR_ "/b") == 0, "link creates a hard link");
	stat(DIR_ "/a", &st);
	stat(DIR_ "/b", &st2);
	CHECK(st.st_ino == st2.st_ino && st.st_nlink == 2,
	    "hard links share an inode; nlink is 2");
	CHECK(unlink(DIR_ "/a") == 0 && stat(DIR_ "/b", &st) == 0 &&
	    st.st_nlink == 1, "unlink drops one link");

	int fd = open(DIR_ "/b", O_RDWR);
	unlink(DIR_ "/b");
	CHECK(write(fd, "still", 5) == 5 && lseek(fd, 0, SEEK_SET) == 0,
	    "an unlinked file stays usable while open");
	close(fd);

	CHECK(symlink("target-file", DIR_ "/sym") == 0, "symlink");
	char buf[64];
	ssize_t n = readlink(DIR_ "/sym", buf, sizeof(buf));
	CHECK(n == 11 && memcmp(buf, "target-file", 11) == 0,
	    "readlink returns the target");
	CHECK(stat(DIR_ "/sym", &st) < 0 && errno == ENOENT,
	    "stat follows a dangling symlink: ENOENT");
	CHECK(lstat(DIR_ "/sym", &st) == 0 && S_ISLNK(st.st_mode),
	    "lstat sees the link itself");
	CHECK(faccessat(AT_FDCWD, DIR_ "/sym", F_OK, 0) < 0 &&
	    faccessat(AT_FDCWD, DIR_ "/sym", F_OK, AT_SYMLINK_NOFOLLOW) == 0,
	    "faccessat with AT_SYMLINK_NOFOLLOW checks the link");
	close(open(DIR_ "/target-file", O_CREAT | O_WRONLY, 0600));
	CHECK(stat(DIR_ "/sym", &st) == 0 && S_ISREG(st.st_mode),
	    "stat through a symlink");
	symlink("loop2", DIR_ "/loop1");
	symlink("loop1", DIR_ "/loop2");
	CHECK(open(DIR_ "/loop1", O_RDONLY) < 0 && errno == ELOOP,
	    "symlink loop: ELOOP");
}

static void test_rename(void)
{
	struct stat st;

	close(open(DIR_ "/r1", O_CREAT | O_WRONLY, 0644));
	close(open(DIR_ "/r2", O_CREAT | O_WRONLY, 0644));
	stat(DIR_ "/r1", &st);
	ino_t ino = st.st_ino;
	CHECK(rename(DIR_ "/r1", DIR_ "/r2") == 0, "rename over an existing file");
	CHECK(stat(DIR_ "/r2", &st) == 0 && st.st_ino == ino &&
	    access(DIR_ "/r1", F_OK) < 0, "target replaced atomically");

	mkdir(DIR_ "/d1", 0755);
	mkdir(DIR_ "/d1/sub", 0755);
	CHECK(rename(DIR_ "/d1", DIR_ "/d1/sub/x") < 0 && errno == EINVAL,
	    "moving a directory into itself: EINVAL");
	CHECK(rename(DIR_ "/d1", DIR_ "/d2") == 0 && stat(DIR_ "/d2/sub", &st) == 0,
	    "rename a directory");
	CHECK(rename(DIR_ "/r2", DIR_ "/d2") < 0 && errno == EISDIR,
	    "file over directory: EISDIR");
}

static void test_dirs(void)
{
	struct stat st;
	char cwd[PATH_MAX];

	CHECK(mkdir(DIR_ "/m", 0755) == 0, "mkdir");
	CHECK(mkdir(DIR_ "/m", 0755) < 0 && errno == EEXIST, "mkdir twice: EEXIST");
	stat(DIR_, &st);
	nlink_t before = st.st_nlink;
	mkdir(DIR_ "/m/inner", 0755);
	CHECK(rmdir(DIR_ "/m") < 0 && errno == ENOTEMPTY, "rmdir non-empty: ENOTEMPTY");
	CHECK(rmdir(DIR_ "/m/inner") == 0 && rmdir(DIR_ "/m") == 0, "rmdir");
	stat(DIR_, &st);
	CHECK(st.st_nlink == before - 1, "a subdirectory counts as a link");
	CHECK(unlink(DIR_) < 0 && errno == EISDIR, "unlink on a directory fails");

	mkdir(DIR_ "/c", 0755);
	mkdir(DIR_ "/c/d", 0755);
	CHECK(chdir(DIR_ "/c/d") == 0 && getcwd(cwd, sizeof(cwd)) &&
	    strcmp(cwd, DIR_ "/c/d") == 0, "getcwd after chdir: %s", cwd);
	CHECK(chdir("../..") == 0 && getcwd(cwd, sizeof(cwd)) &&
	    strcmp(cwd, DIR_) == 0, "chdir .. walks up");
	CHECK(chdir("/dev") == 0 && chdir("..") == 0 && getcwd(cwd, sizeof(cwd)) &&
	    strcmp(cwd, "/") == 0, ".. crosses back over a mount point");
	chdir(DIR_);
	CHECK(getcwd(cwd, 5) == NULL && errno == ERANGE,
	    "getcwd with a short buffer: ERANGE");

	/* readdir lists ".", ".." and what we created. */
	DIR *d = opendir(DIR_ "/c");
	int dot = 0, dotdot = 0, sub = 0;
	struct dirent *e;
	while ((e = readdir(d))) {
		dot += strcmp(e->d_name, ".") == 0;
		dotdot += strcmp(e->d_name, "..") == 0;
		sub += strcmp(e->d_name, "d") == 0 && e->d_type == DT_DIR;
	}
	closedir(d);
	CHECK(dot == 1 && dotdot == 1 && sub == 1, "readdir entries");

	/* Many entries need several getdents calls. */
	char name[64];
	mkdir(DIR_ "/many", 0755);
	for (int i = 0; i < 200; i++) {
		snprintf(name, sizeof(name), DIR_ "/many/file-with-long-name-%03d", i);
		close(open(name, O_CREAT | O_WRONLY, 0644));
	}
	int count = 0;
	d = opendir(DIR_ "/many");
	while ((e = readdir(d)))
		count++;
	closedir(d);
	CHECK(count == 202, "readdir over 200 entries (%d)", count);
}

static void test_permissions(void)
{
	int status;

	close(open(DIR_ "/secret", O_CREAT | O_WRONLY, 0600));
	mkdir(DIR_ "/locked", 0700);
	pid_t pid = fork();
	if (pid == 0) {
		int ok = 1;
		if (setgid(65534) < 0 || setuid(65534) < 0)
			_exit(10);
		ok &= getuid() == 65534 && geteuid() == 65534;
		ok &= open(DIR_ "/secret", O_RDONLY) < 0 && errno == EACCES;
		ok &= access(DIR_ "/secret", R_OK) < 0;
		ok &= open(DIR_ "/locked/x", O_CREAT | O_WRONLY, 0644) < 0 &&
		    errno == EACCES;
		ok &= chmod(DIR_ "/secret", 0777) < 0 && errno == EPERM;
		ok &= setuid(0) < 0 && errno == EPERM;
		ok &= kill(1, SIGTERM) < 0 && errno == EPERM;
		_exit(ok ? 0 : 1);
	}
	waitpid(pid, &status, 0);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0,
	    "an unprivileged user is denied (status %d)", WEXITSTATUS(status));

	mode_t old = umask(077);
	close(open(DIR_ "/masked", O_CREAT | O_WRONLY, 0666));
	struct stat st;
	stat(DIR_ "/masked", &st);
	CHECK((st.st_mode & 0777) == 0600, "umask applies to new files");
	umask(old);
	CHECK(chmod(DIR_ "/masked", 04755) == 0 && stat(DIR_ "/masked", &st) == 0 &&
	    (st.st_mode & 07777) == 04755, "chmod sets all mode bits");
}

static void test_devices(void)
{
	char buf[16];
	int fd = open("/dev/null", O_RDWR);

	CHECK(fd >= 0 && write(fd, "abc", 3) == 3 && read(fd, buf, 16) == 0,
	    "/dev/null discards and reads EOF");
	close(fd);
	fd = open("/dev/zero", O_RDONLY);
	memset(buf, 1, sizeof(buf));
	CHECK(read(fd, buf, 16) == 16 && buf[0] == 0 && buf[15] == 0,
	    "/dev/zero reads zeros");
	close(fd);
	fd = open("/dev/full", O_WRONLY);
	CHECK(write(fd, "x", 1) < 0 && errno == ENOSPC, "/dev/full: ENOSPC");
	close(fd);
	struct stat st;
	CHECK(stat("/dev/console", &st) == 0 && S_ISCHR(st.st_mode),
	    "/dev/console is a character device");
	CHECK(mknod(DIR_ "/mynull", S_IFCHR | 0666, (1 << 8) | 3) == 0 &&
	    (fd = open(DIR_ "/mynull", O_WRONLY)) >= 0 && write(fd, "x", 1) == 1,
	    "mknod'd character device works");
	close(fd);
}

/* Read events until none come; return them as "MASK:name" lines. */
static void read_events(int in, char *out, size_t size)
{
	char buf[1024];
	struct pollfd p = { in, POLLIN, 0 };

	out[0] = '\0';
	while (poll(&p, 1, 100) > 0) {
		ssize_t n = read(in, buf, sizeof(buf));
		for (ssize_t off = 0; off < n;) {
			struct inotify_event *e = (void *)(buf + off);
			size_t used = strlen(out);
			snprintf(out + used, size - used, "%x:%s ",
			    (unsigned)e->mask, e->len ? e->name : "");
			off += sizeof(*e) + e->len;
		}
	}
}

static void test_statfs(void)
{
	struct statfs a, b;

	CHECK(statfs("/", &a) == 0 && a.f_type == TMPFS_MAGIC &&
	    a.f_blocks > 0, "statfs: the root is a tmpfs");
	CHECK(statfs("/proc", &b) == 0 && b.f_type == PROC_SUPER_MAGIC,
	    "statfs: /proc is a procfs");
}

static void test_inotify(void)
{
	char ev[512];
	int in = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);

	CHECK(in >= 0, "inotify_init1");
	mkdir(DIR_ "/watched", 0755);
	int wd = inotify_add_watch(in, DIR_ "/watched", IN_ALL_EVENTS);
	CHECK(wd > 0, "inotify_add_watch");

	int fd = open(DIR_ "/watched/a", O_CREAT | O_WRONLY, 0644);
	write(fd, "x", 1);
	close(fd);
	rename(DIR_ "/watched/a", DIR_ "/watched/b");
	unlink(DIR_ "/watched/b");
	mkdir(DIR_ "/watched/sub", 0755);
	read_events(in, ev, sizeof(ev));
	CHECK(strcmp(ev, "100:a 40:a 80:b 200:b 40000100:sub ") == 0,
	    "a directory watch sees create, move and delete");

	int fwd = inotify_add_watch(in, DIR_ "/watched/sub", IN_DELETE_SELF);
	rmdir(DIR_ "/watched/sub");
	read_events(in, ev, sizeof(ev));
	CHECK(strstr(ev, "400:") && strstr(ev, "8000:") &&
	    strstr(ev, "40000200:sub"), "removing a watched directory");
	(void)fwd;

	fd = open(DIR_ "/watched/f", O_CREAT | O_WRONLY, 0644);
	close(fd);
	int f = inotify_add_watch(in, DIR_ "/watched/f",
	    IN_MODIFY | IN_ATTRIB | IN_CLOSE_WRITE);
	read_events(in, ev, sizeof(ev));
	fd = open(DIR_ "/watched/f", O_WRONLY);
	write(fd, "1", 1);
	write(fd, "2", 1);
	close(fd);
	chmod(DIR_ "/watched/f", 0600);
	read_events(in, ev, sizeof(ev));
	CHECK(strcmp(ev, "2: 8: 4: ") == 0,
	    "a file watch: writes merged, then close and chmod");
	CHECK(inotify_rm_watch(in, f) == 0, "inotify_rm_watch");
	read_events(in, ev, sizeof(ev));
	CHECK(strcmp(ev, "8000: ") == 0, "and IN_IGNORED follows");
	close(in);
}

int main(void)
{
	mkdir(DIR_, 0755);
	chdir(DIR_);
	test_open_flags();
	test_large_file();
	test_dup();
	test_links();
	test_rename();
	test_dirs();
	test_permissions();
	test_devices();
	test_inotify();
	test_statfs();
	system("rm -rf " DIR_);
	return DONE();
}
