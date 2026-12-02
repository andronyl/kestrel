/* SPDX-License-Identifier: BSD-2-Clause */
/* The C library: formatting, conversions, sorting, regex, time. */
#include <arpa/inet.h>
#include <iconv.h>
#include <sha1.h>
#include <fnmatch.h>
#include <glob.h>
#include <stdio.h>
#include <sys/stat.h>
#include <string.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <regex.h>
#include <search.h>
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

static int close_to(double a, double b)
{
	return fabs(a - b) <= 1e-12 * (fabs(b) > 1 ? fabs(b) : 1);
}

static void test_math(void)
{
	CHECK(sqrt(2) == 1.4142135623730951, "sqrt is correctly rounded");
	CHECK(close_to(pow(2, 0.5), M_SQRT2) && pow(2, 10) == 1024 &&
	    pow(-2, 3) == -8 && pow(0, 0) == 1, "pow");
	CHECK(isnan(pow(-2, 0.5)), "pow of a negative base: NaN");
	CHECK(close_to(exp(1), M_E) && close_to(log(M_E), 1) &&
	    log10(1000) == 3 && log2(8) == 3, "exp and logs");
	CHECK(close_to(sin(M_PI / 6), 0.5) && close_to(cos(M_PI / 3), 0.5) &&
	    close_to(tan(M_PI / 4), 1), "sin, cos, tan");
	CHECK(close_to(sin(1e6), -0.34999350217129294), "sin of a large argument");
	CHECK(close_to(atan2(1, 1), M_PI_4) && close_to(asin(1), M_PI_2) &&
	    close_to(acos(0), M_PI_2), "inverse trigonometry");
	CHECK(floor(-1.5) == -2 && ceil(-1.5) == -1 && round(2.5) == 3 &&
	    round(-2.5) == -3 && trunc(-1.7) == -1, "rounding functions");
	CHECK(fmod(7.5, 2) == 1.5 && fmod(-7.5, 2) == -1.5, "fmod");
	int e;
	CHECK(frexp(8, &e) == 0.5 && e == 4 && ldexp(0.5, 4) == 8, "frexp/ldexp");
	double ip;
	CHECK(modf(3.25, &ip) == 0.25 && ip == 3, "modf");
	CHECK(close_to(tgamma(5), 24) && close_to(lgamma(10), log(362880)),
	    "gamma functions");
	CHECK(close_to(erf(0.5), 0.5204998778130465) &&
	    close_to(erfc(3), 2.209049699858544e-05), "erf and erfc");
	CHECK(hypot(3, 4) == 5 && cbrt(27) == 3, "hypot and cbrt");
}

/* Reference values from mpmath at 30 digits: J0 J1 Y0 Y1 J5 Y5 J30. */
static const struct { double x; double v[7]; } bessel_ref[] = {
	{ 0.1, { 0.997501562066040032, 0.049937526036242000321, -1.5342386513503668083, -6.4589510947020266377, 2.6030817909644415564e-9, -24461484.502303908563, 3.5107914446214630753e-72 } },
	{ 0.5, { 0.93846980724081290423, 0.24226845767487388638, -0.44451873350670655715, -1.4714723926702430692, 8.053627241357474086e-6, -7946.3014788074733418, 3.2633568289139784981e-51 } },
	{ 1, { 0.76519768655796655145, 0.44005058574493351596, 0.088256964215676957983, -0.78121282130028871655, 0.00024975773021123443138, -260.40586662581222072, 3.4828697942514829022e-42 } },
	{ 2.5, { -0.048383776468197996327, 0.49709410246427403801, 0.49807035961523188783, 0.14591813796678579888, 0.019501625134503219886, -3.830176000740751863, 2.8955641962077116122e-30 } },
	{ 5, { -0.17759677131433830435, -0.32757913759146522204, -0.30851762524903378007, 0.1478631433912268448, 0.26114054612017009005, -0.45369482249110188076, 2.6711772782507988106e-21 } },
	{ 7.9, { 0.19436184484127823969, 0.21917939992175120327, 0.20652094814437576859, -0.18172107728057312765, 0.20747350940067680728, 0.24328702690964158718, 1.7943809060373143327e-15 } },
	{ 10, { -0.2459357644513483352, 0.04347274616886143667, 0.055671167283599391424, 0.24901542420695388392, -0.23406152818679364044, 0.1354030476893623032, 1.5510960782574670069e-12 } },
	{ 12.5, { 0.14688405470042110231, -0.16548380461475971846, -0.17121430684466928735, -0.15383825653750118008, 0.034737699762239727682, -0.23290393783115078509, 7.8366311263301171435e-10 } },
	{ 16.9, { -0.17878338789121921704, -0.080749254250141969975, -0.075431547555802846918, 0.17663144309012717807, -0.18060830272195970173, 0.082375189413375223741, 2.1972122850496003151e-6 } },
	{ 17.1, { -0.1592853315322653069, -0.11351884829143513548, -0.10881904730042998866, 0.15617391314836485521, -0.19173984557320762259, 0.046234885989870222845, 2.9464974042421774048e-6 } },
	{ 20, { 0.16702466434058315473, 0.066833124175850045579, 0.062640596809383831162, -0.16551161436252129586, 0.15116976798239497461, -0.10003576788953242697, 0.00012401536360354327865 } },
	{ 30, { -0.086367983581040211336, -0.11875106261662293652, -0.11729573168666402525, 0.084425570661747234891, -0.14324029551207707699, 0.031627359289264433312, 0.14393585001030721029 } },
	{ 50, { 0.055812327669251815005, -0.097511828125175137661, -0.098064995470077079029, -0.056795668562014767942, -0.081400247696569639644, -0.078548413913081653386, 0.048434257245509417485 } },
	{ 100, { 0.019985850304223122424, -0.077145352014112158033, -0.077244313365083152254, -0.020372312002759793305, -0.074195736964513920834, -0.029480196281661895696, 0.081460129581172222968 } },
	{ 1000, { 0.024786686152420174561, 0.0047283119070895239176, 0.0047159179776228133998, -0.024784331292351778915, 0.0050254069452331860742, -0.024725956719740690746, -0.020271896981075845238 } },
};

static void test_bessel(void)
{
	double worst = 0, worst_x = 0;
	int worst_f = 0, bad = 0;

	for (size_t i = 0; i < sizeof(bessel_ref) / sizeof(bessel_ref[0]); i++) {
		double x = bessel_ref[i].x;
		double got[7] = { j0(x), j1(x), y0(x), y1(x), jn(5, x), yn(5, x),
		    jn(30, x) };
		for (int f = 0; f < 7; f++) {
			double want = bessel_ref[i].v[f];
			double err = fabs(got[f] - want) / (fabs(want) + 1e-300);
			/* Near a zero only the absolute error is meaningful. */
			if (fabs(got[f] - want) < 1e-15)
				err = 0;
			if (err > worst) {
				worst = err;
				worst_x = x;
				worst_f = f;
			}
			if (err > 1e-11)
				bad++;
		}
	}
	CHECK(bad == 0, "Bessel functions agree with mpmath (worst relative "
	    "error %.1e, function %d at x = %g)", worst, worst_f, worst_x);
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

static void test_memstreams(void)
{
	char buf[16], line[16], *p = NULL;
	size_t len = 0;
	FILE *f;

	f = fmemopen(buf, sizeof(buf), "w+");
	fprintf(f, "%d-%s", 42, "abc");
	fflush(f);
	CHECK(strcmp(buf, "42-abc") == 0, "fmemopen: writes land in the buffer");
	rewind(f);
	CHECK(fgets(line, sizeof(line), f) && strcmp(line, "42-abc") == 0,
	    "fmemopen: and read back");
	CHECK(fseek(f, 3, SEEK_SET) == 0 && fgetc(f) == 'a',
	    "fmemopen: seeks");
	fclose(f);

	f = open_memstream(&p, &len);
	for (int i = 0; i < 100; i++)
		fprintf(f, "%02d", i);
	CHECK(len == 200 && strncmp(p, "0001", 4) == 0 &&
	    strcmp(p + 196, "9899") == 0, "open_memstream grows its buffer");
	fclose(f);
	CHECK(p[200] == '\0', "and ends it with a NUL");
	free(p);
}

static int walked, walk_sorted = 1, walk_last = -1;
static void count_node(const void *node, VISIT order, int level)
{
	int v = **(int *const *)node;

	(void)level;
	if (order == postorder || order == leaf) {
		walked++;
		walk_sorted &= v > walk_last;
		walk_last = v;
	}
}

static void test_search(void)
{
	static int keys[1000];
	void *root = NULL;
	int ok = 1;

	for (int i = 0; i < 1000; i++) {
		keys[i] = (i * 7919) % 1000;
		tsearch(&keys[i], &root, cmp_int);
	}
	for (int i = 0; i < 1000; i++) {
		int **p = tfind(&i, &root, cmp_int);
		ok &= p && **p == i;
	}
	CHECK(ok, "tsearch and tfind");
	twalk(root, count_node);
	CHECK(walked == 1000 && walk_sorted, "twalk visits in order");
	for (int i = 0; i < 1000; i += 2)
		ok &= tdelete(&i, &root, cmp_int) != NULL;
	int two = 2, three = 3;
	CHECK(ok && !tfind(&two, &root, cmp_int) && tfind(&three, &root, cmp_int),
	    "tdelete");

	ENTRY e = { "apple", (void *)1 }, *r;
	hcreate(16);
	hsearch(e, ENTER);
	e.key = "pear";
	e.data = (void *)2;
	hsearch(e, ENTER);
	e.key = "apple";
	r = hsearch(e, FIND);
	CHECK(r && r->data == (void *)1, "hsearch");
	e.key = "plum";
	CHECK(!hsearch(e, FIND), "hsearch: missing key");
	hdestroy();
}

static void test_glob(void)
{
	glob_t g;

	mkdir("/tmp/globtest", 0755);
	mkdir("/tmp/globtest/dir", 0755);
	close(open("/tmp/globtest/a.c", O_CREAT | O_WRONLY, 0644));
	close(open("/tmp/globtest/b.c", O_CREAT | O_WRONLY, 0644));
	close(open("/tmp/globtest/.hidden.c", O_CREAT | O_WRONLY, 0644));
	close(open("/tmp/globtest/dir/x.h", O_CREAT | O_WRONLY, 0644));

	CHECK(glob("/tmp/globtest/*.c", 0, NULL, &g) == 0 && g.gl_pathc == 2 &&
	    !strcmp(g.gl_pathv[0], "/tmp/globtest/a.c") &&
	    !strcmp(g.gl_pathv[1], "/tmp/globtest/b.c"),
	    "glob: sorted, and * skips dot files");
	globfree(&g);
	CHECK(glob("/tmp/globtest/*/*.h", GLOB_MARK, NULL, &g) == 0 &&
	    g.gl_pathc == 1 && !strcmp(g.gl_pathv[0], "/tmp/globtest/dir/x.h"),
	    "glob: wildcards in several components");
	globfree(&g);
	CHECK(glob("/tmp/globtest/d*", GLOB_MARK, NULL, &g) == 0 &&
	    !strcmp(g.gl_pathv[0], "/tmp/globtest/dir/"), "glob: GLOB_MARK");
	globfree(&g);
	CHECK(glob("/tmp/globtest/*.z", 0, NULL, &g) == GLOB_NOMATCH,
	    "glob: GLOB_NOMATCH");
	CHECK(glob("/tmp/globtest/*.z", GLOB_NOCHECK, NULL, &g) == 0 &&
	    g.gl_pathc == 1 && !strcmp(g.gl_pathv[0], "/tmp/globtest/*.z"),
	    "glob: GLOB_NOCHECK");
	globfree(&g);
	CHECK(glob("/tmp/globtest/{a,dir/x}.{c,h}", GLOB_BRACE, NULL, &g) == 0 &&
	    g.gl_pathc == 2, "glob: GLOB_BRACE");
	globfree(&g);
	system("rm -rf /tmp/globtest");
}

static void test_sha1(void)
{
	static const struct { const char *in; const char *hex; } v[] = {
		{ "", "da39a3ee5e6b4b0d3255bfef95601890afd80709" },
		{ "abc", "a9993e364706816aba3e25717850c26c9cd0d89d" },
		{ "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
		  "84983e441c3bd26ebaae4aa1f95129e5e54670f1" },
	};
	int ok = 1;

	for (size_t i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
		SHA1_CTX c;
		uint8_t d[20];
		char hex[41];
		SHA1Init(&c);
		/* In two pieces, to exercise the buffering. */
		size_t n = strlen(v[i].in);
		SHA1Update(&c, v[i].in, n / 2);
		SHA1Update(&c, v[i].in + n / 2, n - n / 2);
		SHA1Final(d, &c);
		for (int j = 0; j < 20; j++)
			sprintf(hex + 2 * j, "%02x", d[j]);
		ok &= strcmp(hex, v[i].hex) == 0;
	}
	CHECK(ok, "SHA-1 test vectors (FIPS 180-4)");

	SHA1_CTX c;
	uint8_t d[20];
	char block[1000];
	memset(block, 'a', sizeof(block));
	SHA1Init(&c);
	for (int i = 0; i < 1000; i++)
		SHA1Update(&c, block, sizeof(block));
	SHA1Final(d, &c);
	CHECK(d[0] == 0x34 && d[1] == 0xaa && d[19] == 0x6f,
	    "SHA-1 of a million 'a's");
}

static void test_iconv(void)
{
	char in[] = "caf\xc3\xa9 \xf0\x9f\x90\xa6", mid[64], back[64];
	char *ip = in, *op = mid;
	size_t il = strlen(in), ol = sizeof(mid);
	iconv_t to16 = iconv_open("UTF-16LE", "UTF-8");
	iconv_t from16 = iconv_open("UTF-8", "UTF-16LE");

	CHECK(to16 != (iconv_t)-1 && iconv(to16, &ip, &il, &op, &ol) == 0 &&
	    sizeof(mid) - ol == 14, "iconv UTF-8 to UTF-16 (with a surrogate)");
	size_t n16 = sizeof(mid) - ol;
	ip = mid, il = n16, op = back, ol = sizeof(back);
	CHECK(iconv(from16, &ip, &il, &op, &ol) == 0 &&
	    sizeof(back) - ol == strlen(in) && !memcmp(back, in, strlen(in)),
	    "and back");
	iconv_t l1 = iconv_open("ISO-8859-1", "UTF-8");
	ip = in, il = 5, op = back, ol = sizeof(back);
	CHECK(iconv(l1, &ip, &il, &op, &ol) == 0 &&
	    (unsigned char)back[3] == 0xe9, "UTF-8 to Latin-1");
	ip = in + 6, il = 4, op = back, ol = sizeof(back);
	CHECK(iconv(l1, &ip, &il, &op, &ol) == (size_t)-1 && errno == EILSEQ,
	    "unrepresentable character: EILSEQ");
	char bad[] = "\xc3";
	ip = bad, il = 1, op = back, ol = sizeof(back);
	CHECK(iconv(l1, &ip, &il, &op, &ol) ==
	    (size_t)-1, "truncated input fails");
	CHECK(iconv_open("EBCDIC", "UTF-8") == (iconv_t)-1 && errno == EINVAL,
	    "unknown charset: EINVAL");
	iconv_close(to16);
	iconv_close(from16);
	iconv_close(l1);
}

static void test_inet(void)
{
	unsigned char a[16];
	char out[INET6_ADDRSTRLEN];

	CHECK(inet_pton(AF_INET, "192.168.1.20", a) == 1 && a[0] == 192 &&
	    a[3] == 20, "inet_pton IPv4");
	CHECK(inet_pton(AF_INET, "1.2.3.256", a) == 0 &&
	    inet_pton(AF_INET, "1.2.3", a) == 0 &&
	    inet_pton(AF_INET, "01.2.3.4", a) == 0, "inet_pton rejects bad IPv4");
	CHECK(inet_pton(AF_INET6, "fe80::1:2", a) == 1 && a[0] == 0xfe &&
	    a[13] == 1 && a[15] == 2, "inet_pton IPv6 with ::");
	CHECK(inet_ntop(AF_INET6, a, out, sizeof(out)) &&
	    strcmp(out, "fe80::1:2") == 0, "inet_ntop compresses zeros");
	inet_pton(AF_INET6, "::ffff:10.0.0.1", a);
	CHECK(a[10] == 0xff && a[12] == 10 && a[15] == 1,
	    "inet_pton IPv6 with embedded IPv4");
	CHECK(htons(0x1234) == 0x3412 && ntohl(htonl(0xdeadbeef)) == 0xdeadbeef,
	    "byte order conversion");
}

int main(void)
{
	test_printf();
	test_math();
	test_bessel();
	test_inet();
	test_iconv();
	test_sha1();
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
	test_memstreams();
	test_search();
	test_glob();
	return DONE();
}
