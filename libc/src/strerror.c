/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

static const char *const errors[] = {
	[0]		= "Success",
	[EPERM]		= "Operation not permitted",
	[ENOENT]	= "No such file or directory",
	[ESRCH]		= "No such process",
	[EINTR]		= "Interrupted system call",
	[EIO]		= "Input/output error",
	[ENXIO]		= "No such device or address",
	[E2BIG]		= "Argument list too long",
	[ENOEXEC]	= "Exec format error",
	[EBADF]		= "Bad file descriptor",
	[ECHILD]	= "No child processes",
	[EAGAIN]	= "Resource temporarily unavailable",
	[ENOMEM]	= "Cannot allocate memory",
	[EACCES]	= "Permission denied",
	[EFAULT]	= "Bad address",
	[ENOTBLK]	= "Block device required",
	[EBUSY]		= "Device or resource busy",
	[EEXIST]	= "File exists",
	[EXDEV]		= "Invalid cross-device link",
	[ENODEV]	= "No such device",
	[ENOTDIR]	= "Not a directory",
	[EISDIR]	= "Is a directory",
	[EINVAL]	= "Invalid argument",
	[ENFILE]	= "Too many open files in system",
	[EMFILE]	= "Too many open files",
	[ENOTTY]	= "Inappropriate ioctl for device",
	[ETXTBSY]	= "Text file busy",
	[EFBIG]		= "File too large",
	[ENOSPC]	= "No space left on device",
	[ESPIPE]	= "Illegal seek",
	[EROFS]		= "Read-only file system",
	[EMLINK]	= "Too many links",
	[EPIPE]		= "Broken pipe",
	[EDOM]		= "Numerical argument out of domain",
	[ERANGE]	= "Numerical result out of range",
	[EDEADLK]	= "Resource deadlock avoided",
	[ENAMETOOLONG]	= "File name too long",
	[ENOLCK]	= "No locks available",
	[ENOSYS]	= "Function not implemented",
	[ENOTEMPTY]	= "Directory not empty",
	[ELOOP]		= "Too many levels of symbolic links",
	[EOVERFLOW]	= "Value too large for defined data type",
	[EILSEQ]	= "Invalid or incomplete multibyte character",
	[ENOTSUP]	= "Operation not supported",
	[EAFNOSUPPORT]	= "Address family not supported by protocol",
	[EADDRINUSE]	= "Address already in use",
	[ECONNREFUSED]	= "Connection refused",
	[ENOTSOCK]	= "Socket operation on non-socket",
	[EPROTOTYPE]	= "Protocol wrong type for socket",
	[ELIBBAD]	= "Accessing a corrupted shared library",
	[EPROTONOSUPPORT] = "Protocol not supported",
	[EISCONN]	= "Transport endpoint is already connected",
	[ENOTCONN]	= "Transport endpoint is not connected",
	[ECONNRESET]	= "Connection reset by peer",
	[EINPROGRESS]	= "Operation now in progress",
	[EALREADY]	= "Operation already in progress",
	[EDESTADDRREQ]	= "Destination address required",
	[EMSGSIZE]	= "Message too long",
	[ENOPROTOOPT]	= "Protocol not available",
	[EADDRNOTAVAIL]	= "Cannot assign requested address",
	[ENETUNREACH]	= "Network is unreachable",
	[ETIMEDOUT]	= "Connection timed out",
};

static const char *const signals[_NSIG] = {
	[SIGHUP]	= "Hangup",
	[SIGINT]	= "Interrupt",
	[SIGQUIT]	= "Quit",
	[SIGILL]	= "Illegal instruction",
	[SIGTRAP]	= "Trace/breakpoint trap",
	[SIGABRT]	= "Aborted",
	[SIGBUS]	= "Bus error",
	[SIGFPE]	= "Floating point exception",
	[SIGKILL]	= "Killed",
	[SIGUSR1]	= "User defined signal 1",
	[SIGSEGV]	= "Segmentation fault",
	[SIGUSR2]	= "User defined signal 2",
	[SIGPIPE]	= "Broken pipe",
	[SIGALRM]	= "Alarm clock",
	[SIGTERM]	= "Terminated",
	[SIGCHLD]	= "Child exited",
	[SIGCONT]	= "Continued",
	[SIGSTOP]	= "Stopped (signal)",
	[SIGTSTP]	= "Stopped",
	[SIGTTIN]	= "Stopped (tty input)",
	[SIGTTOU]	= "Stopped (tty output)",
	[SIGURG]	= "Urgent I/O condition",
	[SIGXCPU]	= "CPU time limit exceeded",
	[SIGXFSZ]	= "File size limit exceeded",
	[SIGVTALRM]	= "Virtual timer expired",
	[SIGPROF]	= "Profiling timer expired",
	[SIGWINCH]	= "Window changed",
	[SIGSYS]	= "Bad system call",
};

char *strerror(int err)
{
	static char buf[32];

	if (err >= 0 && (size_t)err < sizeof(errors) / sizeof(errors[0]) &&
	    errors[err])
		return (char *)errors[err];
	snprintf(buf, sizeof(buf), "Unknown error %d", err);
	return buf;
}

int strerror_r(int err, char *buf, size_t len)
{
	const char *msg = strerror(err);

	if (strlen(msg) >= len)
		return ERANGE;
	strcpy(buf, msg);
	return 0;
}

char *strsignal(int sig)
{
	static char buf[32];

	if (sig > 0 && sig < _NSIG && signals[sig])
		return (char *)signals[sig];
	snprintf(buf, sizeof(buf), "Unknown signal %d", sig);
	return buf;
}

void psignal(int sig, const char *msg)
{
	if (msg && *msg)
		fprintf(stderr, "%s: %s\n", msg, strsignal(sig));
	else
		fprintf(stderr, "%s\n", strsignal(sig));
}

void perror(const char *msg)
{
	const char *e = strerror(errno);

	if (msg && *msg)
		fprintf(stderr, "%s: %s\n", msg, e);
	else
		fprintf(stderr, "%s\n", e);
}
