/* SPDX-License-Identifier: BSD-2-Clause */
/* The C library: formatting, conversions, sorting, regex, time. */
#include <fnmatch.h>
#include <limits.h>
#include <regex.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "test.h"

static void test_printf(void)
{
	char buf[128];

#define FMT(want, ...) do {						\
		snprintf(buf, sizeof(buf), __VA_ARGS__);		\
		CHECK_STR(buf, want, #__VA_ARGS__);			\
	} while (0)

	FMT("42", "%d", 42);
	FMT("-42", "%d", -42);
	FMT("  42|42  |00042", "%4d|%-4d|%05d", 42, 42, 42);
	FMT("+5 -5  5", "%+d %+d % d", 5, -5, 5);
	FMT("ff FF 0xff 377 0377", "%x %X %#x %o %#o", 255, 255, 255, 255, 255);
	FMT("4294967295", "%u", 4294967295u);
	FMT("-9223372036854775808", "%lld", LLONG_MIN);
	FMT("18446744073709551615", "%llu", ULLONG_MAX);
	FMT("abc|  abc|abc  |ab", "%s|%5s|%-5s|%.2s", "abc", "abc", "abc", "abc");
	FMT("x|%", "%c|%%", 'x');
	FMT("0x1234", "%p", (void *)0x1234);
	FMT("00007", "%.5d", 7);
	FMT("3.141593", "%f", 3.14159265);
	FMT("3.14", "%.2f", 3.14159265);
	FMT("2.50", "%.2f", 2.5);
	FMT("-0.5", "%.1f", -0.5);
	FMT("0.000", "%.3f", 0.0);
	FMT("1000000.0", "%.1f", 1e6);
	FMT("1.000000e+03", "%e", 1000.0);
	FMT("1.5e-05", "%g", 0.000015);
	FMT("100", "%g", 100.0);
	FMT("0.1", "%g", 0.1);
	FMT("inf nan", "%f %f", __builtin_inf(), __builtin_nan(""));
	FMT("[   1.50]", "[%7.2f]", 1.5);

	int n = snprintf(buf, 4, "%s", "truncated");
	CHECK(n == 9 && strcmp(buf, "tru") == 0,
	    "snprintf truncates and returns the full length");
#undef FMT
}

static void test_scanf(void)
{
	int a, b;
	char word[16], rest[16];
	unsigned x;

	CHECK(sscanf("12 34", "%d %d", &a, &b) == 2 && a == 12 && b == 34,
	    "sscanf two ints");
	CHECK(sscanf("key=value", "%[^=]=%s", word, rest) == 2 &&
	    strcmp(word, "key") == 0 && strcmp(rest, "value") == 0,
	    "sscanf scan set");
	CHECK(sscanf("ff", "%x", &x) == 1 && x == 255, "sscanf hex");
	CHECK(sscanf("abc", "%d", &a) == 0, "sscanf mismatch returns 0");
}

static void test_conversions(void)
{
	char *end;

	CHECK(strtol("  -123xyz", &end, 10) == -123 && strcmp(end, "xyz") == 0,
	    "strtol with trailing text");
	CHECK(strtol("0x1f", NULL, 0) == 31 && strtol("017", NULL, 0) == 15,
	    "strtol base detection");
	errno = 0;
	CHECK(strtol("99999999999", NULL, 10) == LONG_MAX && errno == ERANGE,
	    "strtol overflow: ERANGE");
	CHECK(strtoul("4294967295", NULL, 10) == 4294967295UL,
	    "strtoul full range");
	CHECK(strtoll("-9223372036854775808", NULL, 10) == LLONG_MIN,
	    "strtoll minimum");
	double d = strtod("2.5e3", &end);
	CHECK(d == 2500.0 && *end == '\0', "strtod with exponent");
	CHECK(atoi("  77") == 77, "atoi");
}

static int cmp_int(const void *a, const void *b)
{
	return *(const int *)a - *(const int *)b;
}

static void test_sort(void)
{
	int v[100], ok = 1;

	for (int i = 0; i < 100; i++)
		v[i] = (i * 37) % 101;
	qsort(v, 100, sizeof(int), cmp_int);
	for (int i = 1; i < 100; i++)
		if (v[i - 1] > v[i])
			ok = 0;
	CHECK(ok, "qsort orders 100 integers");
	int key = v[42];
	CHECK(bsearch(&key, v, 100, sizeof(int), cmp_int) == &v[42],
	    "bsearch finds an element");
	key = 1000;
	CHECK(!bsearch(&key, v, 100, sizeof(int), cmp_int),
	    "bsearch misses an absent element");
}

static void test_strings(void)
{
	char buf[32];
	char s[] = "a,b,,c";
	char *save, *tok;
	int n = 0;

	for (tok = strtok_r(s, ",", &save); tok; tok = strtok_r(NULL, ",", &save))
		n++;
	CHECK(n == 3, "strtok_r skips empty fields");
	CHECK(strstr("hello world", "o w") != NULL && !strstr("abc", "abd"),
	    "strstr");
	CHECK(strspn("aaab", "a") == 3 && strcspn("abc", "c") == 2,
	    "strspn and strcspn");
	CHECK(strlcpy(buf, "overflowing string", 8) == 18 &&
	    strcmp(buf, "overflo") == 0, "strlcpy truncates safely");
	memmove(buf + 1, buf, 7);
	CHECK(memcmp(buf, "ooverflo", 8) == 0, "memmove with overlap");
	CHECK(strcmp("a", "b") < 0 && strcmp("b", "a") > 0 &&
	    strcmp("\xff", "a") > 0, "strcmp compares as unsigned");
	char *dup = strdup("copy");
	CHECK(dup && strcmp(dup, "copy") == 0, "strdup");
	free(dup);
}

static void test_malloc(void)
{
	void *p[64];
	int ok = 1;

	for (int round = 0; round < 3; round++) {
		for (int i = 0; i < 64; i++) {
			p[i] = malloc(i * 97 + 1);
			if (!p[i] || ((unsigned long)p[i] & 15))
				ok = 0;
			else
				memset(p[i], i, i * 97 + 1);
		}
		for (int i = 0; i < 64; i += 2)
			free(p[i]);
		for (int i = 1; i < 64; i += 2) {
			unsigned char *c = p[i];
			if (c[0] != i || c[i * 97] != i)
				ok = 0;
			p[i] = realloc(p[i], i * 200 + 10);
			c = p[i];
			if (!c || c[0] != i || c[i * 97] != i)
				ok = 0;
			free(p[i]);
		}
	}
	CHECK(ok, "malloc/realloc/free keep data and 16-byte alignment");
	CHECK(calloc(SIZE_MAX / 2, 4) == NULL && errno == ENOMEM,
	    "calloc overflow is detected");
}

static void test_regex(void)
{
	regex_t re;
	regmatch_t m[3];

	CHECK(regcomp(&re, "^a.c$", 0) == 0 && regexec(&re, "abc", 0, NULL, 0) == 0 &&
	    regexec(&re, "abcd", 0, NULL, 0) == REG_NOMATCH, "BRE anchors and dot");
	regfree(&re);
	CHECK(regcomp(&re, "\\(ab\\)*c", 0) == 0 &&
	    regexec(&re, "xababc", 2, m, 0) == 0 && m[0].rm_so == 1 &&
	    m[0].rm_eo == 6 && m[1].rm_so == 3, "BRE group and star");
	regfree(&re);
	CHECK(regcomp(&re, "(cat|dog)s?", REG_EXTENDED) == 0 &&
	    regexec(&re, "hotdogs", 2, m, 0) == 0 && m[1].rm_so == 3 &&
	    m[1].rm_eo == 6, "ERE alternation");
	regfree(&re);
	CHECK(regcomp(&re, "[[:digit:]]{3}-[0-9]+", REG_EXTENDED) == 0 &&
	    regexec(&re, "call 555-1234", 0, NULL, 0) == 0 &&
	    regexec(&re, "call 55-1234", 0, NULL, 0) != 0, "ERE bounds and classes");
	regfree(&re);
	CHECK(regcomp(&re, "HELLO", REG_ICASE) == 0 &&
	    regexec(&re, "say hello", 0, NULL, 0) == 0, "REG_ICASE");
	regfree(&re);
	CHECK(regcomp(&re, "\\(a*\\)b\\1", 0) == 0 &&
	    regexec(&re, "aabaa", 0, NULL, 0) == 0 &&
	    regexec(&re, "aaba", 1, m, 0) == 0 && m[0].rm_eo - m[0].rm_so == 3,
	    "back-references");
	regfree(&re);
	CHECK(regcomp(&re, "a[", 0) == REG_EBRACK, "unterminated bracket: REG_EBRACK");
	CHECK(regcomp(&re, "(a", REG_EXTENDED) == REG_EPAREN, "unbalanced paren");
}

static void test_fnmatch(void)
{
	CHECK(fnmatch("*.c", "main.c", 0) == 0 && fnmatch("*.c", "main.h", 0) != 0,
	    "fnmatch star");
	CHECK(fnmatch("[a-c]?", "bz", 0) == 0 && fnmatch("[!a-c]?", "bz", 0) != 0,
	    "fnmatch bracket and negation");
	CHECK(fnmatch("*", ".hidden", FNM_PERIOD) != 0, "FNM_PERIOD");
	CHECK(fnmatch("a/*", "a/b/c", FNM_PATHNAME) != 0, "FNM_PATHNAME");
	CHECK(fnmatch("\\*", "*", 0) == 0 && fnmatch("\\*", "x", 0) != 0,
	    "escaped metacharacter");
}

static void test_time(void)
{
	struct tm tm;
	time_t t = 951782400;	/* 2000-02-29 00:00:00 UTC */
	char buf[64];

	gmtime_r(&t, &tm);
	CHECK(tm.tm_year == 100 && tm.tm_mon == 1 && tm.tm_mday == 29 &&
	    tm.tm_wday == 2 && tm.tm_yday == 59, "gmtime on a leap day");
	strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %a %j", &tm);
	CHECK_STR(buf, "2000-02-29 00:00:00 Tue 060", "strftime");
	tm.tm_mday += 1;
	CHECK(mktime(&tm) == t + 86400 && tm.tm_mon == 2 && tm.tm_mday == 1,
	    "mktime normalises the date");
	t = -1;
	gmtime_r(&t, &tm);
	CHECK(tm.tm_year == 69 && tm.tm_hour == 23 && tm.tm_sec == 59,
	    "gmtime before the epoch");
	CHECK(time(NULL) > 1600000000, "the clock is set from the RTC");
}

static void test_getopt(void)
{
	char *argv[] = { "prog", "-ab", "-c", "val", "-dfoo", "file", NULL };
	int argc = 6, c;
	char seen[32] = "";

	optind = 1;
	while ((c = getopt(argc, argv, "abc:d:")) != -1) {
		size_t n = strlen(seen);
		seen[n] = c;
		seen[n + 1] = '\0';
		if (c == 'c' || c == 'd')
			strcat(seen, optarg);
	}
	CHECK_STR(seen, "abcvaldfoo", "getopt clustering and arguments");
	CHECK(optind == 5, "optind points at the first operand");
}

static void test_env(void)
{
	CHECK(setenv("KTEST", "one", 1) == 0 && strcmp(getenv("KTEST"), "one") == 0,
	    "setenv/getenv");
	setenv("KTEST", "two", 0);
	CHECK(strcmp(getenv("KTEST"), "one") == 0, "setenv without overwrite");
	CHECK(unsetenv("KTEST") == 0 && getenv("KTEST") == NULL, "unsetenv");
}

static void test_realpath(void)
{
	char buf[PATH_MAX];

	CHECK(realpath("/bin/../etc/./passwd", buf) &&
	    strcmp(buf, "/etc/passwd") == 0, "realpath: %s", buf);
	symlink("/etc", "/tmp/etclink");
	CHECK(realpath("/tmp/etclink/passwd", buf) &&
	    strcmp(buf, "/etc/passwd") == 0, "realpath through a symlink");
	unlink("/tmp/etclink");
	CHECK(!realpath("/no/such/path", buf) && errno == ENOENT,
	    "realpath of a missing path");
}

static jmp_buf jb;

static void jump(int depth)
{
	if (depth == 0)
		longjmp(jb, 7);
	jump(depth - 1);
}

static void test_setjmp(void)
{
	volatile int count = 0;
	int r = setjmp(jb);

	count++;
	if (r == 0)
		jump(10);
	CHECK(r == 7 && count == 2, "longjmp unwinds to setjmp");
}

static void test_stdio(void)
{
	const char *path = "/tmp/stdio-test";
	FILE *f = fopen(path, "w+");
	char line[64];

	CHECK(f != NULL, "fopen w+");
	fprintf(f, "line one\nline %d\n", 2);
	rewind(f);
	CHECK(fgets(line, sizeof(line), f) && strcmp(line, "line one\n") == 0,
	    "fgets after rewind");
	CHECK(ftell(f) == 9, "ftell accounts for buffered data");
	int c = fgetc(f);
	ungetc(c, f);
	CHECK(fgetc(f) == 'l', "ungetc");
	fseek(f, 0, SEEK_END);
	CHECK(ftell(f) == 16, "fseek to end");
	fclose(f);

	f = popen("echo piped; exit 3", "r");
	CHECK(f && fgets(line, sizeof(line), f) && strcmp(line, "piped\n") == 0,
	    "popen reads command output");
	int status = pclose(f);
	CHECK(status >> 8 == 3, "pclose returns the exit status");
	unlink(path);
}

int main(void)
{
	test_printf();
	test_scanf();
	test_conversions();
	test_sort();
	test_strings();
	test_malloc();
	test_regex();
	test_fnmatch();
	test_time();
	test_getopt();
	test_env();
	test_realpath();
	test_setjmp();
	test_stdio();
	return DONE();
}
