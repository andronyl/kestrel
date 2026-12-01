/* SPDX-License-Identifier: BSD-2-Clause */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/*
 * Core of the strto* family: parse an unsigned magnitude that may not
 * exceed 'limit', recording the sign separately.
 */
static uintmax_t parse_int(const char *s, char **end, int base,
    uintmax_t limit, int *neg, int *overflow)
{
	const char *p = s;
	uintmax_t v = 0;
	int any = 0;

	*neg = 0;
	*overflow = 0;
	while (isspace((unsigned char)*p))
		p++;
	if (*p == '+' || *p == '-')
		*neg = *p++ == '-';
	if ((base == 0 || base == 16) && p[0] == '0' &&
	    (p[1] | 32) == 'x' && isxdigit((unsigned char)p[2])) {
		p += 2;
		base = 16;
	} else if (base == 0) {
		base = p[0] == '0' ? 8 : 10;
	}
	if (base < 2 || base > 36) {
		errno = EINVAL;
		if (end)
			*end = (char *)s;
		return 0;
	}

	for (;; p++) {
		int d;
		if (isdigit((unsigned char)*p))
			d = *p - '0';
		else if (isalpha((unsigned char)*p))
			d = (*p | 32) - 'a' + 10;
		else
			break;
		if (d >= base)
			break;
		any = 1;
		if (v > (limit - d) / base)
			*overflow = 1;
		else
			v = v * base + d;
	}
	if (end)
		*end = (char *)(any ? p : s);
	return v;
}

static intmax_t to_signed(const char *s, char **end, int base,
    intmax_t min, intmax_t max)
{
	int neg, ovf;
	uintmax_t lim = (uintmax_t)max + 1;	/* magnitude of min */
	uintmax_t v = parse_int(s, end, base, lim, &neg, &ovf);

	if (ovf || (!neg && v > (uintmax_t)max)) {
		errno = ERANGE;
		return neg ? min : max;
	}
	return neg ? (intmax_t)(0 - v) : (intmax_t)v;
}

static uintmax_t to_unsigned(const char *s, char **end, int base,
    uintmax_t max)
{
	int neg, ovf;
	uintmax_t v = parse_int(s, end, base, max, &neg, &ovf);

	if (ovf) {
		errno = ERANGE;
		return max;
	}
	return neg ? -v : v;
}

long strtol(const char *restrict s, char **restrict end, int base)
{
	return to_signed(s, end, base, LONG_MIN, LONG_MAX);
}

long long strtoll(const char *restrict s, char **restrict end, int base)
{
	return to_signed(s, end, base, LLONG_MIN, LLONG_MAX);
}

intmax_t strtoimax(const char *s, char **end, int base)
{
	return to_signed(s, end, base, INTMAX_MIN, INTMAX_MAX);
}

unsigned long strtoul(const char *restrict s, char **restrict end, int base)
{
	return to_unsigned(s, end, base, ULONG_MAX);
}

unsigned long long strtoull(const char *restrict s, char **restrict end,
    int base)
{
	return to_unsigned(s, end, base, ULLONG_MAX);
}

uintmax_t strtoumax(const char *s, char **end, int base)
{
	return to_unsigned(s, end, base, UINTMAX_MAX);
}

int atoi(const char *s) { return (int)strtol(s, NULL, 10); }
long atol(const char *s) { return strtol(s, NULL, 10); }
long long atoll(const char *s) { return strtoll(s, NULL, 10); }

double strtod(const char *restrict s, char **restrict end)
{
	const char *p = s;
	double v = 0, scale = 1;
	int neg = 0, any = 0, exp = 0;

	while (isspace((unsigned char)*p))
		p++;
	if (*p == '+' || *p == '-')
		neg = *p++ == '-';
	if (strncasecmp(p, "inf", 3) == 0) {
		p += strncasecmp(p, "infinity", 8) == 0 ? 8 : 3;
		if (end)
			*end = (char *)p;
		return neg ? -__builtin_inf() : __builtin_inf();
	}
	if (strncasecmp(p, "nan", 3) == 0) {
		if (end)
			*end = (char *)p + 3;
		return __builtin_nan("");
	}
	for (; isdigit((unsigned char)*p); p++, any = 1)
		v = v * 10 + (*p - '0');
	if (*p == '.') {
		for (p++; isdigit((unsigned char)*p); p++, any = 1) {
			scale /= 10;
			v += (*p - '0') * scale;
		}
	}
	if (!any) {
		if (end)
			*end = (char *)s;
		return 0;
	}
	if ((*p | 32) == 'e') {
		const char *q = p + 1;
		int eneg = 0;
		if (*q == '+' || *q == '-')
			eneg = *q++ == '-';
		if (isdigit((unsigned char)*q)) {
			for (; isdigit((unsigned char)*q); q++)
				if (exp < 10000)
					exp = exp * 10 + (*q - '0');
			p = q;
			if (eneg)
				exp = -exp;
		}
	}
	for (; exp > 0; exp--)
		v *= 10;
	for (; exp < 0; exp++)
		v /= 10;
	if (end)
		*end = (char *)p;
	return neg ? -v : v;
}

double atof(const char *s) { return strtod(s, NULL); }

int abs(int i) { return i < 0 ? -i : i; }
intmax_t imaxabs(intmax_t i) { return i < 0 ? -i : i; }
imaxdiv_t imaxdiv(intmax_t a, intmax_t b) { return (imaxdiv_t){ a / b, a % b }; }
long labs(long i) { return i < 0 ? -i : i; }
long long llabs(long long i) { return i < 0 ? -i : i; }
div_t div(int a, int b) { return (div_t){ a / b, a % b }; }
ldiv_t ldiv(long a, long b) { return (ldiv_t){ a / b, a % b }; }
lldiv_t lldiv(long long a, long long b) { return (lldiv_t){ a / b, a % b }; }

static unsigned long long rand_state = 1;

void srand(unsigned seed)
{
	rand_state = seed - 1;
}

int rand(void)
{
	/* 64-bit LCG (Knuth's MMIX constants); return the high bits. */
	rand_state = rand_state * 6364136223846793005ULL + 1;
	return (int)(rand_state >> 33);
}

int rand_r(unsigned *seed)
{
	unsigned x = *seed;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*seed = x;
	return (int)(x & RAND_MAX);
}

/*
 * random(): the additive lagged Fibonacci generator of BSD,
 * x[i] = x[i-3] + x[i-31] (mod 2^32), returning the top 31 bits.  The
 * state array may be supplied with initstate(); we always use degree 31,
 * so a state shorter than that is refused.
 */
#define RANDOM_DEG	31
#define RANDOM_SEP	3

static uint32_t random_table[RANDOM_DEG];
static uint32_t *rstate = random_table;
static int rfront = RANDOM_SEP, rrear = 0;

void srandom(unsigned seed)
{
	rstate[0] = seed ? seed : 1;
	/* Park-Miller seeding, as BSD does, for a well-mixed start. */
	for (int i = 1; i < RANDOM_DEG; i++) {
		int32_t hi = (int32_t)rstate[i - 1] / 127773;
		int32_t lo = (int32_t)rstate[i - 1] % 127773;
		int32_t w = 16807 * lo - 2836 * hi;
		rstate[i] = w < 0 ? w + 2147483647 : w;
	}
	rfront = RANDOM_SEP;
	rrear = 0;
	for (int i = 0; i < 10 * RANDOM_DEG; i++)
		random();
}

long random(void)
{
	static bool seeded;

	if (!seeded) {
		seeded = true;
		if (rstate == random_table)
			srandom(1);
	}
	rstate[rfront] += rstate[rrear];
	uint32_t r = rstate[rfront] >> 1;
	rfront = (rfront + 1) % RANDOM_DEG;
	rrear = (rrear + 1) % RANDOM_DEG;
	return r;
}

char *initstate(unsigned seed, char *state, size_t n)
{
	char *old = (char *)rstate;

	if (n < RANDOM_DEG * sizeof(uint32_t)) {
		errno = EINVAL;
		return NULL;
	}
	rstate = (uint32_t *)(void *)state;
	srandom(seed);
	return old;
}

char *setstate(char *state)
{
	char *old = (char *)rstate;

	rstate = (uint32_t *)(void *)state;
	return old;
}

/* ---------------------------------------------------------- environment */

extern char **environ;
static char **owned_env;	/* environ array allocated by us, if any */

static char **env_find(const char *name, size_t len)
{
	if (!environ)
		return NULL;
	for (char **e = environ; *e; e++)
		if (strncmp(*e, name, len) == 0 && (*e)[len] == '=')
			return e;
	return NULL;
}

char *getenv(const char *name)
{
	size_t len = strlen(name);
	char **e = env_find(name, len);

	return e ? *e + len + 1 : NULL;
}

static int env_add(char *entry)
{
	size_t n = 0;

	while (environ && environ[n])
		n++;
	char **v = malloc((n + 2) * sizeof(char *));
	if (!v)
		return -1;
	if (n)
		memcpy(v, environ, n * sizeof(char *));
	v[n] = entry;
	v[n + 1] = NULL;
	free(owned_env);
	environ = owned_env = v;
	return 0;
}

int putenv(char *string)
{
	char *eq = strchr(string, '=');
	char **e;

	if (!eq || eq == string) {
		errno = EINVAL;
		return -1;
	}
	e = env_find(string, eq - string);
	if (e) {
		*e = string;
		return 0;
	}
	return env_add(string);
}

/*
 * Strings passed to setenv() are copied and, since a pointer to the old
 * value may still be in use, never freed.  That leak is the usual price
 * of this interface.
 */
int setenv(const char *name, const char *value, int overwrite)
{
	size_t nlen = strlen(name), vlen = strlen(value);
	char **e;
	char *entry;

	if (!nlen || strchr(name, '=')) {
		errno = EINVAL;
		return -1;
	}
	e = env_find(name, nlen);
	if (e && !overwrite)
		return 0;
	entry = malloc(nlen + vlen + 2);
	if (!entry)
		return -1;
	memcpy(entry, name, nlen);
	entry[nlen] = '=';
	memcpy(entry + nlen + 1, value, vlen + 1);
	if (e) {
		*e = entry;
		return 0;
	}
	return env_add(entry);
}

int unsetenv(const char *name)
{
	size_t len = strlen(name);
	char **e;

	if (!len || strchr(name, '=')) {
		errno = EINVAL;
		return -1;
	}
	while ((e = env_find(name, len)))
		for (; *e; e++)
			e[0] = e[1];
	return 0;
}

/* ------------------------------------------------------ sort and search */

static void swap(char *a, char *b, size_t size)
{
	while (size--) {
		char t = *a;
		*a++ = *b;
		*b++ = t;
	}
}

typedef int (*cmp_r_fn)(const void *, const void *, void *);

static void sift_down(char *base, size_t start, size_t n, size_t size,
    cmp_r_fn cmp, void *arg)
{
	size_t root = start;

	for (;;) {
		size_t child = 2 * root + 1;
		if (child >= n)
			return;
		if (child + 1 < n &&
		    cmp(base + child * size, base + (child + 1) * size, arg) < 0)
			child++;
		if (cmp(base + root * size, base + child * size, arg) >= 0)
			return;
		swap(base + root * size, base + child * size, size);
		root = child;
	}
}

/*
 * Heapsort: O(n log n) worst case and no recursion.  Not stable, which
 * the C standard does not require.  qsort_r has the GNU argument order.
 */
void qsort_r(void *base, size_t n, size_t size, cmp_r_fn cmp, void *arg)
{
	char *b = base;

	if (n < 2 || size == 0)
		return;
	for (size_t i = n / 2; i-- > 0;)
		sift_down(b, i, n, size, cmp, arg);
	for (size_t end = n - 1; end > 0; end--) {
		swap(b, b + end * size, size);
		sift_down(b, 0, end, size, cmp, arg);
	}
}

static int call_plain(const void *a, const void *b, void *cmp)
{
	return (*(int (**)(const void *, const void *))cmp)(a, b);
}

void qsort(void *base, size_t n, size_t size,
    int (*cmp)(const void *, const void *))
{
	qsort_r(base, n, size, call_plain, &cmp);
}

void *bsearch(const void *key, const void *base, size_t n, size_t size,
    int (*cmp)(const void *, const void *))
{
	const char *b = base;

	while (n) {
		const char *mid = b + (n / 2) * size;
		int c = cmp(key, mid);
		if (c == 0)
			return (void *)mid;
		if (c > 0) {
			b = mid + size;
			n -= n / 2 + 1;
		} else {
			n /= 2;
		}
	}
	return NULL;
}

/* ------------------------------------------------------------- processes */

int system(const char *command)
{
	struct sigaction ign = { .sa_handler = SIG_IGN }, oint, oquit;
	sigset_t block, omask;
	int status;
	pid_t pid;

	if (!command)
		return access("/bin/sh", X_OK) == 0;

	sigemptyset(&block);
	sigaddset(&block, SIGCHLD);
	sigprocmask(SIG_BLOCK, &block, &omask);
	sigaction(SIGINT, &ign, &oint);
	sigaction(SIGQUIT, &ign, &oquit);

	pid = fork();
	if (pid == 0) {
		sigaction(SIGINT, &oint, NULL);
		sigaction(SIGQUIT, &oquit, NULL);
		sigprocmask(SIG_SETMASK, &omask, NULL);
		execl("/bin/sh", "sh", "-c", command, (char *)NULL);
		_exit(127);
	}
	if (pid < 0) {
		status = -1;
	} else {
		while (waitpid(pid, &status, 0) < 0)
			if (errno != EINTR) {
				status = -1;
				break;
			}
	}

	sigaction(SIGINT, &oint, NULL);
	sigaction(SIGQUIT, &oquit, NULL);
	sigprocmask(SIG_SETMASK, &omask, NULL);
	return status;
}

/* ---------------------------------------------------------------- paths */

/*
 * Resolve path to an absolute name without ".", ".." or symbolic links,
 * one component at a time.
 */
char *realpath(const char *restrict path, char *restrict resolved)
{
	char *out = resolved ? resolved : malloc(PATH_MAX);
	char *work = malloc(PATH_MAX * 2);
	int links = 0;

	if (!out || !work)
		goto fail;
	if (!*path) {
		errno = ENOENT;
		goto fail;
	}

	if (*path == '/') {
		strcpy(out, "/");
	} else if (!getcwd(out, PATH_MAX)) {
		goto fail;
	}
	if (strlen(path) >= PATH_MAX) {
		errno = ENAMETOOLONG;
		goto fail;
	}
	strcpy(work, path);

	char *p = work;
	while (*p) {
		while (*p == '/')
			p++;
		if (!*p)
			break;
		char *comp = p;
		while (*p && *p != '/')
			p++;
		size_t len = p - comp;

		if (len == 1 && comp[0] == '.')
			continue;
		if (len == 2 && comp[0] == '.' && comp[1] == '.') {
			char *slash = strrchr(out, '/');
			if (slash == out)
				out[1] = '\0';
			else
				*slash = '\0';
			continue;
		}

		size_t olen = strlen(out);
		if (olen + 1 + len >= PATH_MAX) {
			errno = ENAMETOOLONG;
			goto fail;
		}
		if (olen > 1)
			out[olen++] = '/';
		memcpy(out + olen, comp, len);
		out[olen + len] = '\0';

		struct stat st;
		if (lstat(out, &st) < 0)
			goto fail;
		if (S_ISLNK(st.st_mode)) {
			char target[PATH_MAX];
			ssize_t n;
			if (++links > 8) {
				errno = ELOOP;
				goto fail;
			}
			n = readlink(out, target, sizeof(target) - 1);
			if (n < 0)
				goto fail;
			target[n] = '\0';
			/* Splice the target in front of what remains. */
			size_t rest = strlen(p);
			if ((size_t)n + rest + 1 >= PATH_MAX * 2) {
				errno = ENAMETOOLONG;
				goto fail;
			}
			memmove(work + n, p, rest + 1);
			memcpy(work, target, n);
			p = work;
			if (target[0] == '/') {
				strcpy(out, "/");
			} else {
				char *slash = strrchr(out, '/');
				if (slash == out)
					out[1] = '\0';
				else
					*slash = '\0';
			}
		} else if (*p && !S_ISDIR(st.st_mode)) {
			errno = ENOTDIR;
			goto fail;
		}
	}
	free(work);
	return out;
fail:
	free(work);
	if (!resolved)
		free(out);
	return NULL;
}

/* Replace the six Xs before a suffix of suffixlen characters. */
static int fill_template_suffix(char *tmpl, size_t suffixlen)
{
	static const char chars[] =
	    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
	size_t len = strlen(tmpl);
	static unsigned seed;

	if (len < 6 + suffixlen ||
	    strncmp(tmpl + len - suffixlen - 6, "XXXXXX", 6) != 0) {
		errno = EINVAL;
		return -1;
	}
	if (!seed)
		seed = (unsigned)time(NULL) ^ ((unsigned)getpid() << 16);
	for (size_t i = len - suffixlen - 6; i < len - suffixlen; i++)
		tmpl[i] = chars[rand_r(&seed) % (sizeof(chars) - 1)];
	return 0;
}

static int fill_template(char *tmpl)
{
	return fill_template_suffix(tmpl, 0);
}

/* Unsafe by design (the name can be taken before it is used); provided
 * for old programs.  New code should use mkstemp(). */
char *mktemp(char *tmpl)
{
	struct stat st;

	for (int tries = 0; tries < 100; tries++) {
		if (fill_template(tmpl) < 0) {
			tmpl[0] = '\0';
			return tmpl;
		}
		if (lstat(tmpl, &st) < 0 && errno == ENOENT)
			return tmpl;
	}
	tmpl[0] = '\0';
	return tmpl;
}

int mkstemp(char *tmpl)
{
	for (int tries = 0; tries < 100; tries++) {
		if (fill_template(tmpl) < 0)
			return -1;
		int fd = open(tmpl, O_RDWR | O_CREAT | O_EXCL, 0600);
		if (fd >= 0 || errno != EEXIST)
			return fd;
	}
	return -1;
}

int mkostemps(char *tmpl, int suffixlen, int flags)
{
	for (int tries = 0; tries < 100; tries++) {
		if (suffixlen < 0 || fill_template_suffix(tmpl, suffixlen) < 0)
			return -1;
		int fd = open(tmpl, O_RDWR | O_CREAT | O_EXCL |
		    (flags & (O_CLOEXEC | O_APPEND | O_SYNC)), 0600);
		if (fd >= 0 || errno != EEXIST)
			return fd;
	}
	return -1;
}

int mkostemp(char *tmpl, int flags)
{
	return mkostemps(tmpl, 0, flags);
}

int mkstemps(char *tmpl, int suffixlen)
{
	return mkostemps(tmpl, suffixlen, 0);
}

char *mkdtemp(char *tmpl)
{
	for (int tries = 0; tries < 100; tries++) {
		if (fill_template(tmpl) < 0)
			return NULL;
		if (mkdir(tmpl, 0700) == 0)
			return tmpl;
		if (errno != EEXIST)
			return NULL;
	}
	return NULL;
}

/* Conversion is done in double precision and then narrowed or widened. */
float strtof(const char *restrict s, char **restrict end)
{
	return (float)strtod(s, end);
}

long double strtold(const char *restrict s, char **restrict end)
{
	return strtod(s, end);
}
