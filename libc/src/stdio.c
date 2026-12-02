/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Buffered streams.
 *
 * A stream is either reading (rpos..rend holds unread bytes) or writing
 * (buf..wpos holds unflushed bytes), never both; switching direction
 * flushes or discards the buffer first, as C requires an fflush() or
 * fseek() between the two anyway.
 *
 * Each stream has a recursive lock, as POSIX requires: every function
 * here holds it while it works on the stream, and flockfile() lets a
 * program hold it across several calls.  The *_unlocked functions are
 * the same without it.
 *
 * Most streams are open files.  Others (fopencookie, and fmemopen and
 * open_memstream built on it) do their I/O through functions they are
 * given; the helpers below choose.
 */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "internal.h"
#include "pthread_impl.h"
#include <stdio_ext.h>

#define F_READ		0x01
#define F_WRITE		0x02
#define F_EOF		0x04
#define F_ERR		0x08
#define F_LBF		0x10	/* line buffered */
#define F_NBF		0x20	/* unbuffered */
#define F_OWNBUF	0x40	/* buf was malloc()ed by us */
#define F_STATIC	0x80	/* stdin/stdout/stderr: never freed */
#define F_TTYCHECKED	0x100

#define UNGET_MAX	8

struct __FILE {
	int		fd;
	int		flags;
	unsigned char	*buf;
	size_t		size;
	unsigned char	*rpos, *rend;	/* read buffer */
	unsigned char	*wpos;		/* write buffer end */
	unsigned char	unget[UNGET_MAX];
	int		nunget;
	pid_t		pid;		/* popen() child */
	FILE		*next;
	bool		custom;		/* I/O through io, not fd */
	cookie_io_functions_t io;
	void		*cookie;
	volatile int	lock;		/* see flockfile() */
	struct __pthread *owner;
	int		lockcount;
};

static unsigned char stdin_buf[BUFSIZ], stdout_buf[BUFSIZ];

static FILE std_streams[3] = {
	{ .fd = 0, .flags = F_READ | F_STATIC, .buf = stdin_buf,
	  .size = BUFSIZ },
	{ .fd = 1, .flags = F_WRITE | F_STATIC, .buf = stdout_buf,
	  .size = BUFSIZ },
	{ .fd = 2, .flags = F_WRITE | F_STATIC | F_NBF | F_TTYCHECKED },
};

FILE *const stdin = &std_streams[0];
FILE *const stdout = &std_streams[1];
FILE *const stderr = &std_streams[2];

static FILE *open_streams;	/* everything but the standard three */
static volatile int list_lock;	/* guards open_streams */

/* ------------------------------------------------------------ locking */

void flockfile(FILE *f)
{
	struct __pthread *me = __self();

	if (f->owner == me) {
		f->lockcount++;
		return;
	}
	__lock(&f->lock);
	f->owner = me;
	f->lockcount = 1;
}

int ftrylockfile(FILE *f)
{
	struct __pthread *me = __self();

	if (f->owner == me) {
		f->lockcount++;
		return 0;
	}
	if (__sync_val_compare_and_swap(&f->lock, 0, 1) != 0)
		return -1;
	f->owner = me;
	f->lockcount = 1;
	return 0;
}

void funlockfile(FILE *f)
{
	if (--f->lockcount == 0) {
		f->owner = NULL;
		__unlock(&f->lock);
	}
}

/* ----------------------------------------------- the underlying I/O */

static ssize_t s_read(FILE *f, void *buf, size_t n)
{
	if (!f->custom)
		return read(f->fd, buf, n);
	if (!f->io.read) {
		errno = EBADF;
		return -1;
	}
	return f->io.read(f->cookie, buf, n);
}

static ssize_t s_write(FILE *f, const void *buf, size_t n)
{
	if (!f->custom)
		return write(f->fd, buf, n);
	if (!f->io.write) {
		errno = EBADF;
		return -1;
	}
	return f->io.write(f->cookie, buf, n);
}

static off_t s_seek(FILE *f, off_t off, int whence)
{
	if (!f->custom)
		return lseek(f->fd, off, whence);
	if (!f->io.seek) {
		errno = ESPIPE;
		return -1;
	}
	return f->io.seek(f->cookie, &off, whence) < 0 ? -1 : off;
}

static int s_close(FILE *f)
{
	if (!f->custom)
		return close(f->fd);
	return f->io.close ? f->io.close(f->cookie) : 0;
}

/* Interactive streams are line buffered (C11 7.21.3p7). */
static void check_tty(FILE *f)
{
	if (f->flags & F_TTYCHECKED)
		return;
	f->flags |= F_TTYCHECKED;
	if (!(f->flags & F_NBF) && !f->custom && isatty(f->fd))
		f->flags |= F_LBF;
}

static int ensure_buf(FILE *f)
{
	if (f->buf || (f->flags & F_NBF))
		return 0;
	f->buf = malloc(BUFSIZ);
	if (!f->buf) {
		f->flags |= F_NBF;
		return 0;
	}
	f->size = BUFSIZ;
	f->flags |= F_OWNBUF;
	return 0;
}

static int write_all(FILE *f, const unsigned char *p, size_t n)
{
	while (n) {
		ssize_t w = s_write(f, p, n);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			f->flags |= F_ERR;
			return EOF;
		}
		p += w;
		n -= w;
	}
	return 0;
}

static int flush_write(FILE *f)
{
	if (!f->wpos || f->wpos == f->buf)
		return 0;
	size_t n = f->wpos - f->buf;
	f->wpos = f->buf;
	return write_all(f, f->buf, n);
}

/* Drop read-ahead, moving the file offset back to the logical position. */
static void drop_read(FILE *f)
{
	off_t unread = (f->rend - f->rpos) + f->nunget;

	if (unread)
		s_seek(f, -unread, SEEK_CUR);
	f->rpos = f->rend = NULL;
	f->nunget = 0;
}

int fflush_unlocked(FILE *f)
{
	if (f->wpos)
		return flush_write(f);
	if (f->rpos)
		drop_read(f);
	return 0;
}

int fflush(FILE *f)
{
	int ret = 0;

	if (!f) {
		for (int i = 0; i < 3; i++)
			if (fflush(&std_streams[i]))
				ret = EOF;
		__lock(&list_lock);
		for (FILE *s = open_streams; s; s = s->next)
			if (fflush(s))
				ret = EOF;
		__unlock(&list_lock);
		return ret;
	}
	flockfile(f);
	ret = fflush_unlocked(f);
	funlockfile(f);
	return ret;
}

/*
 * Before reading, write out line-buffered output (a prompt, say).  A
 * stream another thread is using is skipped: that thread will flush it.
 */
void __stdio_flush_linebuf(void)
{
	if ((stdout->flags & F_LBF) && ftrylockfile(stdout) == 0) {
		flush_write(stdout);
		funlockfile(stdout);
	}
	if (__sync_val_compare_and_swap(&list_lock, 0, 1) != 0)
		return;
	for (FILE *s = open_streams; s; s = s->next)
		if ((s->flags & F_LBF) && ftrylockfile(s) == 0) {
			flush_write(s);
			funlockfile(s);
		}
	__unlock(&list_lock);
}

void __stdio_exit(void)
{
	fflush(NULL);
}

static int to_write(FILE *f)
{
	if (!(f->flags & F_WRITE)) {
		f->flags |= F_ERR;
		errno = EBADF;
		return EOF;
	}
	if (f->rpos)
		drop_read(f);
	check_tty(f);
	ensure_buf(f);
	if (!f->wpos)
		f->wpos = f->buf;
	return 0;
}

size_t fwrite_unlocked(const void *restrict ptr, size_t size, size_t n,
    FILE *restrict f)
{
	const unsigned char *p = ptr;
	size_t total;

	if (size == 0 || n == 0)
		return 0;
	total = size * n;
	if (to_write(f))
		return 0;

	if (f->flags & F_NBF || !f->buf) {
		if (write_all(f, p, total))
			return 0;
		return n;
	}

	size_t left = total;
	while (left) {
		size_t room = f->size - (f->wpos - f->buf);
		if (room == 0) {
			if (flush_write(f))
				return (total - left) / size;
			continue;
		}
		/* Large writes bypass the buffer entirely. */
		if (f->wpos == f->buf && left >= f->size) {
			if (write_all(f, p, left))
				return (total - left) / size;
			left = 0;
			break;
		}
		size_t chunk = left < room ? left : room;
		memcpy(f->wpos, p, chunk);
		f->wpos += chunk;
		p += chunk;
		left -= chunk;
	}

	if ((f->flags & F_LBF) && memchr(ptr, '\n', total))
		if (flush_write(f))
			return 0;
	return n;
}

size_t fwrite(const void *restrict ptr, size_t size, size_t n,
    FILE *restrict f)
{
	flockfile(f);
	n = fwrite_unlocked(ptr, size, n, f);
	funlockfile(f);
	return n;
}

int fputc_unlocked(int c, FILE *f)
{
	unsigned char ch = c;

	if (f->wpos && f->wpos < f->buf + f->size && !(f->flags & F_LBF)) {
		*f->wpos++ = ch;	/* the common case */
		return ch;
	}
	return fwrite_unlocked(&ch, 1, 1, f) == 1 ? ch : EOF;
}

int putc_unlocked(int c, FILE *f) { return fputc_unlocked(c, f); }
int putchar_unlocked(int c) { return fputc_unlocked(c, stdout); }

int fputc(int c, FILE *f)
{
	flockfile(f);
	c = fputc_unlocked(c, f);
	funlockfile(f);
	return c;
}

int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }

int fputs(const char *restrict s, FILE *restrict f)
{
	size_t len = strlen(s);

	return fwrite(s, 1, len, f) == len || len == 0 ? 0 : EOF;
}

int puts(const char *s)
{
	int ret = 0;

	flockfile(stdout);
	if (fputs(s, stdout) == EOF || fputc_unlocked('\n', stdout) == EOF)
		ret = EOF;
	funlockfile(stdout);
	if (ret == EOF)
		return EOF;
	return 0;
}

static int to_read(FILE *f)
{
	if (!(f->flags & F_READ)) {
		f->flags |= F_ERR;
		errno = EBADF;
		return EOF;
	}
	if (f->wpos) {
		if (flush_write(f))
			return EOF;
		f->wpos = NULL;
	}
	check_tty(f);
	ensure_buf(f);
	return 0;
}

/* Refill the read buffer; returns the number of bytes now available. */
static ssize_t refill(FILE *f)
{
	unsigned char *dst = f->buf;
	size_t cap = f->size;
	ssize_t n;

	/* Show any prompt before blocking on input. */
	__stdio_flush_linebuf();

	if (!dst) {
		/* Unbuffered: read one byte into the pushback area. */
		dst = f->unget + UNGET_MAX - 1;
		cap = 1;
	}
	do
		n = s_read(f, dst, cap);
	while (n < 0 && errno == EINTR);

	if (n <= 0) {
		f->flags |= n == 0 ? F_EOF : F_ERR;
		return 0;
	}
	f->rpos = dst;
	f->rend = dst + n;
	return n;
}

int fgetc_unlocked(FILE *f)
{
	if (f->nunget)
		return f->unget[--f->nunget];
	if (to_read(f))
		return EOF;
	if (f->rpos == f->rend && refill(f) == 0)
		return EOF;
	return *f->rpos++;
}

int getc_unlocked(FILE *f) { return fgetc_unlocked(f); }
int getchar_unlocked(void) { return fgetc_unlocked(stdin); }

int fgetc(FILE *f)
{
	int c;

	flockfile(f);
	c = fgetc_unlocked(f);
	funlockfile(f);
	return c;
}

int getc(FILE *f) { return fgetc(f); }
int getchar(void) { return fgetc(stdin); }

int ungetc(int c, FILE *f)
{
	flockfile(f);
	if (c == EOF || f->nunget == UNGET_MAX) {
		c = EOF;
	} else {
		f->unget[f->nunget++] = c;
		f->flags &= ~F_EOF;
		c = (unsigned char)c;
	}
	funlockfile(f);
	return c;
}

size_t fread_unlocked(void *restrict ptr, size_t size, size_t n,
    FILE *restrict f)
{
	unsigned char *p = ptr;
	size_t total, done = 0;

	if (size == 0 || n == 0)
		return 0;
	total = size * n;
	while (done < total && f->nunget)
		p[done++] = f->unget[--f->nunget];
	if (to_read(f))
		return done / size;

	while (done < total) {
		size_t avail = f->rend - f->rpos;
		if (avail == 0) {
			if (refill(f) == 0)
				break;
			continue;
		}
		size_t chunk = total - done < avail ? total - done : avail;
		memcpy(p + done, f->rpos, chunk);
		f->rpos += chunk;
		done += chunk;
	}
	return done / size;
}

size_t fread(void *restrict ptr, size_t size, size_t n, FILE *restrict f)
{
	flockfile(f);
	n = fread_unlocked(ptr, size, n, f);
	funlockfile(f);
	return n;
}

char *fgets(char *restrict s, int n, FILE *restrict f)
{
	int i = 0;

	if (n <= 0)
		return NULL;
	flockfile(f);
	while (i < n - 1) {
		int c = fgetc_unlocked(f);
		if (c == EOF)
			break;
		s[i++] = c;
		if (c == '\n')
			break;
	}
	funlockfile(f);
	if (i == 0)
		return NULL;
	s[i] = '\0';
	return s;
}

ssize_t getdelim(char **restrict line, size_t *restrict n, int delim,
    FILE *restrict f)
{
	size_t len = 0;
	int c;

	if (!line || !n) {
		errno = EINVAL;
		return -1;
	}
	flockfile(f);
	for (;;) {
		c = fgetc_unlocked(f);
		if (c == EOF)
			break;
		if (len + 2 > *n || !*line) {
			size_t cap = *n ? *n * 2 : 128;
			while (cap < len + 2)
				cap *= 2;
			char *p = realloc(*line, cap);
			if (!p) {
				f->flags |= F_ERR;
				funlockfile(f);
				return -1;
			}
			*line = p;
			*n = cap;
		}
		(*line)[len++] = c;
		if (c == delim)
			break;
	}
	funlockfile(f);
	if (len == 0)
		return -1;
	(*line)[len] = '\0';
	return len;
}

ssize_t getline(char **restrict line, size_t *restrict n, FILE *restrict f)
{
	return getdelim(line, n, '\n', f);
}

/* ------------------------------------------------------ open and close */

static int parse_mode(const char *mode, int *sflags)
{
	int oflags, rw;

	switch (*mode) {
	case 'r':
		oflags = O_RDONLY;
		rw = F_READ;
		break;
	case 'w':
		oflags = O_WRONLY | O_CREAT | O_TRUNC;
		rw = F_WRITE;
		break;
	case 'a':
		oflags = O_WRONLY | O_CREAT | O_APPEND;
		rw = F_WRITE;
		break;
	default:
		errno = EINVAL;
		return -1;
	}
	for (mode++; *mode; mode++) {
		if (*mode == '+') {
			oflags = (oflags & ~O_ACCMODE) | O_RDWR;
			rw = F_READ | F_WRITE;
		} else if (*mode == 'x') {
			oflags |= O_EXCL;
		} else if (*mode == 'e') {
			oflags |= O_CLOEXEC;
		}
	}
	*sflags = rw;
	return oflags;
}

static FILE *new_stream(int fd, int flags)
{
	FILE *f = calloc(1, sizeof(*f));

	if (!f)
		return NULL;
	f->fd = fd;
	f->flags = flags;
	__lock(&list_lock);
	f->next = open_streams;
	open_streams = f;
	__unlock(&list_lock);
	return f;
}

FILE *fopen(const char *restrict path, const char *restrict mode)
{
	int sflags, oflags = parse_mode(mode, &sflags);
	int fd;
	FILE *f;

	if (oflags < 0)
		return NULL;
	fd = open(path, oflags, 0666);
	if (fd < 0)
		return NULL;
	f = new_stream(fd, sflags);
	if (!f)
		close(fd);
	return f;
}

/* A stream whose I/O is done by the given functions (glibc). */
FILE *fopencookie(void *cookie, const char *mode, cookie_io_functions_t io)
{
	int sflags;
	FILE *f;

	if (parse_mode(mode, &sflags) < 0)
		return NULL;
	if (!(f = new_stream(-1, sflags)))
		return NULL;
	f->custom = true;
	f->io = io;
	f->cookie = cookie;
	if (*mode == 'a' && io.seek) {
		off_t end = 0;
		io.seek(cookie, &end, SEEK_END);
	}
	return f;
}

FILE *fdopen(int fd, const char *mode)
{
	int sflags;

	if (parse_mode(mode, &sflags) < 0)
		return NULL;
	if (fcntl(fd, F_GETFL) < 0)
		return NULL;
	return new_stream(fd, sflags);
}

static void unlink_stream(FILE *f)
{
	__lock(&list_lock);
	for (FILE **pp = &open_streams; *pp; pp = &(*pp)->next) {
		if (*pp == f) {
			*pp = f->next;
			break;
		}
	}
	__unlock(&list_lock);
}

int fclose(FILE *f)
{
	int ret;

	flockfile(f);
	ret = fflush_unlocked(f);
	if (s_close(f) < 0)
		ret = EOF;
	if (f->flags & F_OWNBUF)
		free(f->buf);
	f->buf = NULL;
	f->rpos = f->rend = f->wpos = NULL;
	f->fd = -1;
	if (f->flags & F_STATIC) {
		f->flags = F_STATIC | F_ERR;
		funlockfile(f);
		return ret;
	}
	f->flags = F_ERR | F_NBF;
	/* Unlock before taking the list lock, which fflush(NULL) takes first. */
	funlockfile(f);
	unlink_stream(f);
	free(f);
	return ret;
}

FILE *freopen(const char *restrict path, const char *restrict mode,
    FILE *restrict f)
{
	int sflags, oflags = parse_mode(mode, &sflags);
	int fd;

	flockfile(f);
	fflush_unlocked(f);
	if (oflags < 0 || !path) {
		if (!path)
			errno = EINVAL;
		funlockfile(f);
		return NULL;
	}
	fd = open(path, oflags, 0666);
	if (fd < 0) {
		funlockfile(f);
		return NULL;
	}
	if (f->fd >= 0 && fd != f->fd) {
		dup2(fd, f->fd);
		close(fd);
		fd = f->fd;
	}
	f->fd = fd;
	f->flags = (f->flags & (F_STATIC | F_OWNBUF | F_NBF)) | sflags;
	f->rpos = f->rend = f->wpos = NULL;
	f->nunget = 0;
	funlockfile(f);
	return f;
}

static int setvbuf_unlocked(FILE *f, char *buf, int mode, size_t size)
{
	if (mode != _IONBF && mode != _IOLBF && mode != _IOFBF)
		return -1;
	if (f->flags & F_OWNBUF)
		free(f->buf);
	f->flags &= ~(F_LBF | F_NBF | F_OWNBUF);
	f->flags |= F_TTYCHECKED;
	f->buf = NULL;
	f->size = 0;

	switch (mode) {
	case _IONBF:
		f->flags |= F_NBF;
		return 0;
	case _IOLBF:
		f->flags |= F_LBF;
		break;
	case _IOFBF:
		break;
	default:
		return -1;
	}
	if (buf && size) {
		f->buf = (unsigned char *)buf;
		f->size = size;
	}
	return 0;
}

int setvbuf(FILE *restrict f, char *restrict buf, int mode, size_t size)
{
	int ret;

	flockfile(f);
	ret = setvbuf_unlocked(f, buf, mode, size);
	funlockfile(f);
	return ret;
}

void setbuf(FILE *restrict f, char *restrict buf)
{
	setvbuf(f, buf, buf ? _IOFBF : _IONBF, BUFSIZ);
}

FILE *popen(const char *command, const char *mode)
{
	int fds[2];
	int reading = mode[0] == 'r';
	pid_t pid;
	FILE *f;

	if ((mode[0] != 'r' && mode[0] != 'w') || mode[1]) {
		errno = EINVAL;
		return NULL;
	}
	if (pipe(fds) < 0)
		return NULL;
	fflush(NULL);
	pid = fork();
	if (pid < 0) {
		close(fds[0]);
		close(fds[1]);
		return NULL;
	}
	if (pid == 0) {
		int target = reading ? 1 : 0;
		int mine = reading ? fds[1] : fds[0];
		close(reading ? fds[0] : fds[1]);
		if (mine != target) {
			dup2(mine, target);
			close(mine);
		}
		/* POSIX: streams from earlier popen()s are closed in the child. */
		for (FILE *s = open_streams; s; s = s->next)
			if (s->pid)
				close(s->fd);
		execl("/bin/sh", "sh", "-c", command, (char *)NULL);
		_exit(127);
	}
	close(reading ? fds[1] : fds[0]);
	f = new_stream(reading ? fds[0] : fds[1], reading ? F_READ : F_WRITE);
	if (!f) {
		close(reading ? fds[0] : fds[1]);
		return NULL;
	}
	f->pid = pid;
	return f;
}

int pclose(FILE *f)
{
	pid_t pid = f->pid;
	int status;

	fclose(f);
	while (waitpid(pid, &status, 0) < 0)
		if (errno != EINTR)
			return -1;
	return status;
}

FILE *tmpfile(void)
{
	char path[] = "/tmp/tmpfileXXXXXX";
	int fd = mkstemp(path);
	FILE *f;

	if (fd < 0)
		return NULL;
	unlink(path);
	f = fdopen(fd, "w+");
	if (!f)
		close(fd);
	return f;
}

/* -------------------------------------------------------- positioning */

static int fseeko_unlocked(FILE *f, off_t off, int whence)
{
	if (f->wpos && flush_write(f))
		return -1;
	if (whence == SEEK_CUR)
		off -= (f->rend - f->rpos) + f->nunget;
	f->rpos = f->rend = NULL;
	f->wpos = NULL;
	f->nunget = 0;
	if (s_seek(f, off, whence) < 0)
		return -1;
	f->flags &= ~F_EOF;
	return 0;
}

int fseeko(FILE *f, off_t off, int whence)
{
	int ret;

	flockfile(f);
	ret = fseeko_unlocked(f, off, whence);
	funlockfile(f);
	return ret;
}

int fseek(FILE *f, long off, int whence)
{
	return fseeko(f, off, whence);
}

off_t ftello(FILE *f)
{
	off_t pos;

	flockfile(f);
	pos = s_seek(f, 0, SEEK_CUR);
	if (pos >= 0) {
		if (f->rpos)
			pos -= f->rend - f->rpos;
		pos -= f->nunget;
		if (f->wpos)
			pos += f->wpos - f->buf;
	}
	funlockfile(f);
	return pos < 0 ? -1 : pos;
}

long ftell(FILE *f)
{
	off_t pos = ftello(f);

	if (pos > LONG_MAX) {
		errno = EOVERFLOW;
		return -1;
	}
	return pos;
}

void rewind(FILE *f)
{
	flockfile(f);
	fseeko_unlocked(f, 0, SEEK_SET);
	f->flags &= ~F_ERR;
	funlockfile(f);
}

int fgetpos(FILE *restrict f, fpos_t *restrict pos)
{
	off_t p = ftello(f);

	if (p < 0)
		return -1;
	*pos = p;
	return 0;
}

int fsetpos(FILE *f, const fpos_t *pos)
{
	return fseeko(f, *pos, SEEK_SET);
}

int feof_unlocked(FILE *f) { return !!(f->flags & F_EOF); }
int ferror_unlocked(FILE *f) { return !!(f->flags & F_ERR); }
void clearerr_unlocked(FILE *f) { f->flags &= ~(F_EOF | F_ERR); }
int fileno_unlocked(FILE *f)
{
	if (f->fd < 0)
		errno = EBADF;
	return f->fd;
}

/* A flag read needs no lock; clearing one does. */
int feof(FILE *f) { return feof_unlocked(f); }
int ferror(FILE *f) { return ferror_unlocked(f); }
int fileno(FILE *f) { return fileno_unlocked(f); }

void clearerr(FILE *f)
{
	flockfile(f);
	clearerr_unlocked(f);
	funlockfile(f);
}

int remove(const char *path)
{
	if (unlink(path) == 0)
		return 0;
	if (errno == EISDIR)
		return rmdir(path);
	return -1;
}

/* ------------------------------------------------------- printf family */

static void file_put(struct __fmt_sink *s, const char *p, size_t n)
{
	if (fwrite_unlocked(p, 1, n, s->ctx) != n)
		s->error = 1;
}

/* The whole of one printf's output goes out together. */
int vfprintf(FILE *restrict f, const char *restrict fmt, va_list ap)
{
	struct __fmt_sink sink = { .put = file_put, .ctx = f };
	int n;

	flockfile(f);
	n = __vformat(&sink, fmt, ap);
	funlockfile(f);
	return sink.error ? -1 : n;
}

int fprintf(FILE *restrict f, const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vfprintf(f, fmt, ap);
	va_end(ap);
	return n;
}

int vprintf(const char *restrict fmt, va_list ap)
{
	return vfprintf(stdout, fmt, ap);
}

int printf(const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vfprintf(stdout, fmt, ap);
	va_end(ap);
	return n;
}

static void fd_put(struct __fmt_sink *s, const char *p, size_t n)
{
	int fd = (int)(long)s->ctx;

	while (n) {
		ssize_t w = write(fd, p, n);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			s->error = 1;
			return;
		}
		p += w;
		n -= w;
	}
}

int vdprintf(int fd, const char *restrict fmt, va_list ap)
{
	struct __fmt_sink sink = { .put = fd_put, .ctx = (void *)(long)fd };
	int n = __vformat(&sink, fmt, ap);

	return sink.error ? -1 : n;
}

int dprintf(int fd, const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vdprintf(fd, fmt, ap);
	va_end(ap);
	return n;
}

struct strbuf {
	char	*buf;
	size_t	size;	/* bytes available including the terminator */
	size_t	len;
};

static void str_put(struct __fmt_sink *s, const char *p, size_t n)
{
	struct strbuf *b = s->ctx;

	if (b->len + 1 < b->size) {
		size_t room = b->size - 1 - b->len;
		memcpy(b->buf + b->len, p, n < room ? n : room);
	}
	b->len += n;
}

int vsnprintf(char *restrict s, size_t size, const char *restrict fmt,
    va_list ap)
{
	struct strbuf b = { s, size, 0 };
	struct __fmt_sink sink = { .put = str_put, .ctx = &b };
	int n = __vformat(&sink, fmt, ap);

	if (size)
		s[b.len < size ? b.len : size - 1] = '\0';
	return n;
}

int snprintf(char *restrict s, size_t size, const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(s, size, fmt, ap);
	va_end(ap);
	return n;
}

int vsprintf(char *restrict s, const char *restrict fmt, va_list ap)
{
	return vsnprintf(s, INT_MAX, fmt, ap);
}

int sprintf(char *restrict s, const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(s, INT_MAX, fmt, ap);
	va_end(ap);
	return n;
}

int vasprintf(char **restrict s, const char *restrict fmt, va_list ap)
{
	va_list ap2;
	int n;

	va_copy(ap2, ap);
	n = vsnprintf(NULL, 0, fmt, ap2);
	va_end(ap2);
	if (n < 0)
		return -1;
	*s = malloc(n + 1);
	if (!*s)
		return -1;
	return vsnprintf(*s, n + 1, fmt, ap);
}

int asprintf(char **restrict s, const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vasprintf(s, fmt, ap);
	va_end(ap);
	return n;
}

/* BSD shorthands for setvbuf(). */
void setlinebuf(FILE *f)
{
	setvbuf(f, NULL, _IOLBF, 0);
}

void setbuffer(FILE *f, char *buf, size_t size)
{
	setvbuf(f, buf, buf ? _IOFBF : _IONBF, size);
}

/* ----------------------------------------------------- memory streams */

/*
 * fmemopen: a stream on a buffer of fixed size.  Its contents are the
 * first len bytes; writes past them extend it, and a NUL follows what
 * was written when there is room.
 */
struct fmem {
	char	*buf;
	size_t	size, len, pos;
	bool	mine;		/* allocated here, freed at fclose */
};

static ssize_t fmem_read(void *c, char *buf, size_t n)
{
	struct fmem *m = c;

	if (m->pos >= m->len)
		return 0;
	if (n > m->len - m->pos)
		n = m->len - m->pos;
	memcpy(buf, m->buf + m->pos, n);
	m->pos += n;
	return n;
}

static ssize_t fmem_write(void *c, const char *buf, size_t n)
{
	struct fmem *m = c;

	if (m->pos >= m->size) {
		errno = ENOSPC;
		return -1;
	}
	if (n > m->size - m->pos)
		n = m->size - m->pos;
	memcpy(m->buf + m->pos, buf, n);
	m->pos += n;
	if (m->pos > m->len) {
		m->len = m->pos;
		if (m->len < m->size)
			m->buf[m->len] = '\0';
	}
	return n;
}

static int fmem_seek(void *c, off_t *off, int whence)
{
	struct fmem *m = c;
	off_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ?
	    (off_t)m->pos : (off_t)m->len;

	if (base + *off < 0 || base + *off > (off_t)m->size) {
		errno = EINVAL;
		return -1;
	}
	m->pos = base + *off;
	*off = m->pos;
	return 0;
}

static int fmem_close(void *c)
{
	struct fmem *m = c;

	if (m->mine)
		free(m->buf);
	free(m);
	return 0;
}

FILE *fmemopen(void *restrict buf, size_t size, const char *restrict mode)
{
	cookie_io_functions_t io = { fmem_read, fmem_write, fmem_seek,
	    fmem_close };
	struct fmem *m;
	FILE *f;

	if (size == 0) {
		errno = EINVAL;
		return NULL;
	}
	if (!(m = calloc(1, sizeof(*m))))
		return NULL;
	m->buf = buf;
	m->size = size;
	if (!buf) {
		if (!(m->buf = calloc(1, size))) {
			free(m);
			return NULL;
		}
		m->mine = true;
	}
	if (*mode == 'r')
		m->len = size;
	else if (*mode == 'a')
		m->len = m->pos = strnlen(m->buf, size);
	else
		m->buf[0] = '\0';
	if (!(f = fopencookie(m, mode, io))) {
		fmem_close(m);
		return NULL;
	}
	return f;
}

/*
 * open_memstream: a write-only stream into a buffer that grows.  The
 * stream is unbuffered, so *bufp and *sizep (the position) are current
 * after every write, not only after fflush.
 */
struct memstream {
	char	**bufp;
	size_t	*sizep;
	char	*buf;
	size_t	cap, len, pos;
};

static ssize_t ms_write(void *c, const char *buf, size_t n)
{
	struct memstream *m = c;

	if (m->pos + n + 1 > m->cap) {
		size_t cap = m->cap * 2;
		while (cap < m->pos + n + 1)
			cap *= 2;
		char *nb = realloc(m->buf, cap);
		if (!nb)
			return -1;
		memset(nb + m->cap, 0, cap - m->cap);
		m->buf = nb;
		m->cap = cap;
	}
	memcpy(m->buf + m->pos, buf, n);
	m->pos += n;
	if (m->pos > m->len)
		m->len = m->pos;
	*m->bufp = m->buf;
	*m->sizep = m->pos;
	return n;
}

static int ms_seek(void *c, off_t *off, int whence)
{
	struct memstream *m = c;
	off_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ?
	    (off_t)m->pos : (off_t)m->len;

	if (base + *off < 0) {
		errno = EINVAL;
		return -1;
	}
	m->pos = base + *off;
	*off = m->pos;
	if (m->pos + 1 > m->cap && ms_write(c, "", 0) < 0)
		return -1;
	*m->sizep = m->pos;
	return 0;
}

static int ms_close(void *c)
{
	free(c);		/* the buffer is the caller's now */
	return 0;
}

FILE *open_memstream(char **bufp, size_t *sizep)
{
	cookie_io_functions_t io = { NULL, ms_write, ms_seek, ms_close };
	struct memstream *m = calloc(1, sizeof(*m));
	FILE *f;

	if (!m)
		return NULL;
	m->cap = 64;
	if (!(m->buf = calloc(1, m->cap))) {
		free(m);
		return NULL;
	}
	m->bufp = bufp;
	m->sizep = sizep;
	*bufp = m->buf;
	*sizep = 0;
	if (!(f = fopencookie(m, "w", io))) {
		free(m->buf);
		free(m);
		return NULL;
	}
	f->flags |= F_NBF;
	return f;
}

/* ------------------------------------------------ <stdio_ext.h> */

/*
 * Questions about a stream's state, as Solaris, glibc and musl answer
 * them; gnulib (inside most GNU programs) relies on them rather than
 * reaching into FILE.
 */
size_t __fbufsize(FILE *f)
{
	return f->size;
}

int __freading(FILE *f)
{
	return (f->flags & (F_READ | F_WRITE)) == F_READ || f->rpos ||
	    f->nunget;
}

int __fwriting(FILE *f)
{
	return (f->flags & (F_READ | F_WRITE)) == F_WRITE || f->wpos;
}

int __freadable(FILE *f)
{
	return !!(f->flags & F_READ);
}

int __fwritable(FILE *f)
{
	return !!(f->flags & F_WRITE);
}

int __flbf(FILE *f)
{
	return !!(f->flags & F_LBF);
}

size_t __fpending(FILE *f)
{
	return f->wpos ? (size_t)(f->wpos - f->buf) : 0;
}

void _flushlbf(void)
{
	__stdio_flush_linebuf();
}

/* Locking is always done by the library; the request is noted only. */
int __fsetlocking(FILE *f, int type)
{
	(void)f;
	(void)type;
	return FSETLOCKING_INTERNAL;
}

/* Throw away buffered input and output, unread and unwritten. */
void __fpurge(FILE *f)
{
	flockfile(f);
	f->rpos = f->rend = NULL;
	f->nunget = 0;
	if (f->wpos)
		f->wpos = f->buf;
	funlockfile(f);
}

int fpurge(FILE *f)
{
	__fpurge(f);
	return 0;
}

/* How many bytes a read would get without calling read() (musl). */
size_t __freadahead(FILE *f)
{
	return (f->rpos ? (size_t)(f->rend - f->rpos) : 0) + f->nunget;
}

/* The buffered input itself, while nothing is pushed back (musl). */
const char *__freadptr(FILE *f, size_t *size)
{
	if (f->nunget || !f->rpos || f->rpos == f->rend)
		return NULL;
	*size = f->rend - f->rpos;
	return (const char *)f->rpos;
}

void __freadptrinc(FILE *f, size_t n)
{
	f->rpos += n;
}

void __fseterr(FILE *f)
{
	f->flags |= F_ERR;
}
