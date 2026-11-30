/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * diff - compare two files (or directories, with -r).
 *
 * Lines are compared by hash first and then exactly.  The edit script
 * comes from Myers' O(ND) algorithm in its linear-space form: find the
 * middle snake of the shortest edit, then solve the two halves
 * recursively.  Output is normal (default), context (-c) or unified (-u).
 */
#include <ctype.h>
#include <dirent.h>
#include <err.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum format { NORMAL, CONTEXT, UNIFIED };

static enum format format = NORMAL;
static int context = 3;
static bool ignore_space, ignore_case, brief, recursive;
static int status;

struct file {
	const char	*name;
	char		*data;
	char		**line;		/* start of each line */
	size_t		*len;		/* length, without the newline */
	uint32_t	*hash;
	size_t		n;
	bool		no_newline;	/* last line lacks its newline */
	struct stat	st;
};

/* ------------------------------------------------------------ input */

static uint32_t hash_line(const char *s, size_t len)
{
	uint32_t h = 2166136261u;	/* FNV-1a */

	for (size_t i = 0; i < len; i++) {
		unsigned char c = s[i];
		if (ignore_space && isspace(c)) {
			/* Any run of blanks counts as one; trailing ones as none. */
			while (i + 1 < len && isspace((unsigned char)s[i + 1]))
				i++;
			if (i + 1 == len)
				break;
			c = ' ';
		}
		if (ignore_case)
			c = tolower(c);
		h = (h ^ c) * 16777619u;
	}
	return h;
}

static bool load(struct file *f, const char *name)
{
	FILE *in = strcmp(name, "-") == 0 ? stdin : fopen(name, "r");
	size_t cap = 65536, size = 0, n;

	f->name = name;
	if (!in) {
		warn("%s", name);
		return false;
	}
	if (fstat(fileno(in), &f->st) < 0)
		memset(&f->st, 0, sizeof(f->st));
	f->data = malloc(cap);
	if (!f->data)
		err(2, NULL);
	while ((n = fread(f->data + size, 1, cap - size, in)) > 0) {
		size += n;
		if (size == cap && !(f->data = realloc(f->data, cap *= 2)))
			err(2, NULL);
	}
	if (in != stdin)
		fclose(in);

	size_t lines = 0;
	for (size_t i = 0; i < size; i++)
		if (f->data[i] == '\n')
			lines++;
	f->no_newline = size > 0 && f->data[size - 1] != '\n';
	if (f->no_newline)
		lines++;
	f->line = malloc((lines + 1) * sizeof(char *));
	f->len = malloc((lines + 1) * sizeof(size_t));
	f->hash = malloc((lines + 1) * sizeof(uint32_t));
	if (!f->line || !f->len || !f->hash)
		err(2, NULL);

	f->n = 0;
	for (size_t start = 0; start < size;) {
		char *nl = memchr(f->data + start, '\n', size - start);
		size_t end = nl ? (size_t)(nl - f->data) : size;
		f->line[f->n] = f->data + start;
		f->len[f->n] = end - start;
		f->hash[f->n] = hash_line(f->line[f->n], f->len[f->n]);
		f->n++;
		start = end + 1;
	}
	return true;
}

static bool same_line(const char *a, size_t alen, const char *b, size_t blen)
{
	size_t i = 0, j = 0;

	if (!ignore_space && !ignore_case)
		return alen == blen && memcmp(a, b, alen) == 0;
	for (;;) {
		if (ignore_space) {
			bool sa = i < alen && isspace((unsigned char)a[i]);
			bool sb = j < blen && isspace((unsigned char)b[j]);
			while (i < alen && isspace((unsigned char)a[i]))
				i++;
			while (j < blen && isspace((unsigned char)b[j]))
				j++;
			/* Blank runs must match in presence, except at the end. */
			if (sa != sb && i < alen && j < blen)
				return false;
		}
		if (i == alen || j == blen)
			return i == alen && j == blen;
		int x = (unsigned char)a[i++], y = (unsigned char)b[j++];
		if (ignore_case) {
			x = tolower(x);
			y = tolower(y);
		}
		if (x != y)
			return false;
	}
}

/* ------------------------------------------------------- Myers diff */

static struct file *A, *B;
static bool *deleted, *inserted;	/* per line of A and of B */
static long *vf, *vb;			/* forward and backward V arrays */

/* A final line without its newline differs from the same text with one. */
static bool unterminated(struct file *f, long i)
{
	return f->no_newline && i == (long)f->n - 1;
}

static bool eq(long i, long j)
{
	return A->hash[i] == B->hash[j] &&
	    unterminated(A, i) == unterminated(B, j) &&
	    same_line(A->line[i], A->len[i], B->line[j], B->len[j]);
}

/*
 * Find the middle snake of the shortest edit between A[a0,a1) and
 * B[b0,b1), returning its start (x, y) and end (u, v).
 */
static void middle_snake(long a0, long a1, long b0, long b1, long *sx,
    long *sy, long *ex, long *ey)
{
	long n = a1 - a0, m = b1 - b0, delta = n - m;
	long max = (n + m + 1) / 2;
	bool odd = delta & 1;
	long off = max + 1;

	vf[off + 1] = 0;
	vb[off + 1] = 0;
	for (long d = 0; d <= max; d++) {
		for (long k = -d; k <= d; k += 2) {
			long x = (k == -d || (k != d && vf[off + k - 1] <
			    vf[off + k + 1])) ? vf[off + k + 1] :
			    vf[off + k - 1] + 1;
			long y = x - k, x0 = x, y0 = y;
			while (x < n && y < m && eq(a0 + x, b0 + y))
				x++, y++;
			vf[off + k] = x;
			long c = delta - k;
			if (odd && c >= -(d - 1) && c <= d - 1 &&
			    x + vb[off + c] >= n) {
				*sx = a0 + x0;
				*sy = b0 + y0;
				*ex = a0 + x;
				*ey = b0 + y;
				return;
			}
		}
		for (long k = -d; k <= d; k += 2) {
			long x = (k == -d || (k != d && vb[off + k - 1] <
			    vb[off + k + 1])) ? vb[off + k + 1] :
			    vb[off + k - 1] + 1;
			long y = x - k, x0 = x, y0 = y;
			while (x < n && y < m && eq(a1 - x - 1, b1 - y - 1))
				x++, y++;
			vb[off + k] = x;
			long c = delta - k;
			if (!odd && c >= -d && c <= d && x + vf[off + c] >= n) {
				*sx = a1 - x;
				*sy = b1 - y;
				*ex = a1 - x0;
				*ey = b1 - y0;
				return;
			}
		}
	}
	/* Not reached: a snake always exists within max steps. */
	*sx = *ex = a0;
	*sy = *ey = b0;
}

static void compare(long a0, long a1, long b0, long b1)
{
	/* Trim the common prefix and suffix first; it is cheap. */
	while (a0 < a1 && b0 < b1 && eq(a0, b0))
		a0++, b0++;
	while (a0 < a1 && b0 < b1 && eq(a1 - 1, b1 - 1))
		a1--, b1--;

	if (a0 == a1) {
		for (long j = b0; j < b1; j++)
			inserted[j] = true;
		return;
	}
	if (b0 == b1) {
		for (long i = a0; i < a1; i++)
			deleted[i] = true;
		return;
	}
	long sx, sy, ex, ey;
	middle_snake(a0, a1, b0, b1, &sx, &sy, &ex, &ey);
	compare(a0, sx, b0, sy);
	compare(ex, a1, ey, b1);
}

/* ------------------------------------------------------------ output */

struct hunk {
	long a0, a1, b0, b1;	/* changed ranges [a0,a1) and [b0,b1) */
};

static struct hunk *hunks;
static size_t nhunks;

static void collect_hunks(void)
{
	size_t cap = 16;
	long i = 0, j = 0;

	nhunks = 0;
	hunks = malloc(cap * sizeof(*hunks));
	if (!hunks)
		err(2, NULL);
	while (i < (long)A->n || j < (long)B->n) {
		if (i < (long)A->n && j < (long)B->n && !deleted[i] &&
		    !inserted[j]) {
			i++, j++;
			continue;
		}
		struct hunk h = { i, i, j, j };
		while (h.a1 < (long)A->n && deleted[h.a1])
			h.a1++;
		while (h.b1 < (long)B->n && inserted[h.b1])
			h.b1++;
		if (nhunks == cap && !(hunks = realloc(hunks, (cap *= 2) *
		    sizeof(*hunks))))
			err(2, NULL);
		hunks[nhunks++] = h;
		i = h.a1;
		j = h.b1;
	}
}

static void print_line(char prefix, const char *sep, struct file *f, long i)
{
	printf("%c%s", prefix, sep);
	fwrite(f->line[i], 1, f->len[i], stdout);
	putchar('\n');
	if (i == (long)f->n - 1 && f->no_newline)
		puts("\\ No newline at end of file");
}

static void range(long a, long b)
{
	/* Normal format: 1-based line numbers; "a,b" or just "a". */
	if (b - a > 1)
		printf("%ld,%ld", a + 1, b);
	else
		printf("%ld", b > a ? a + 1 : a);
}

static void print_normal(void)
{
	for (size_t h = 0; h < nhunks; h++) {
		struct hunk *k = &hunks[h];
		char op = k->a0 == k->a1 ? 'a' : k->b0 == k->b1 ? 'd' : 'c';
		range(k->a0, k->a1 > k->a0 ? k->a1 : k->a0);
		putchar(op);
		range(k->b0, k->b1 > k->b0 ? k->b1 : k->b0);
		putchar('\n');
		for (long i = k->a0; i < k->a1; i++)
			print_line('<', " ", A, i);
		if (op == 'c')
			puts("---");
		for (long j = k->b0; j < k->b1; j++)
			print_line('>', " ", B, j);
	}
}

static void header(const char *mark, struct file *f)
{
	char when[64] = "";
	struct tm tm;

	if (f->st.st_mtime) {
		gmtime_r(&f->st.st_mtime, &tm);
		strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S +0000", &tm);
	}
	printf("%s %s\t%s\n", mark, f->name, when);
}

/* Group hunks that are within 2*context lines of each other. */
static size_t group_end(size_t first)
{
	size_t last = first;

	while (last + 1 < nhunks &&
	    hunks[last + 1].a0 - hunks[last].a1 <= 2 * context)
		last++;
	return last;
}

static void print_unified(void)
{
	header("---", A);
	header("+++", B);
	for (size_t first = 0; first < nhunks;) {
		size_t last = group_end(first);
		long a0 = hunks[first].a0 - context, b0 = hunks[first].b0 - context;
		long a1 = hunks[last].a1 + context, b1 = hunks[last].b1 + context;
		if (a0 < 0) { b0 -= a0; a0 = 0; }
		if (b0 < 0) { a0 -= b0; b0 = 0; }
		if (a1 > (long)A->n) a1 = A->n;
		if (b1 > (long)B->n) b1 = B->n;

		printf("@@ -%ld", a1 > a0 ? a0 + 1 : a0);
		if (a1 - a0 != 1)
			printf(",%ld", a1 - a0);
		printf(" +%ld", b1 > b0 ? b0 + 1 : b0);
		if (b1 - b0 != 1)
			printf(",%ld", b1 - b0);
		puts(" @@");

		long i = a0, j = b0;
		for (size_t h = first; h <= last; h++) {
			for (; i < hunks[h].a0; i++, j++)
				print_line(' ', "", A, i);
			for (; i < hunks[h].a1; i++)
				print_line('-', "", A, i);
			for (; j < hunks[h].b1; j++)
				print_line('+', "", B, j);
		}
		for (; i < a1; i++)
			print_line(' ', "", A, i);
		first = last + 1;
	}
}

static void print_context(void)
{
	header("***", A);
	header("---", B);
	for (size_t first = 0; first < nhunks;) {
		size_t last = group_end(first);
		long a0 = hunks[first].a0 - context, b0 = hunks[first].b0 - context;
		long a1 = hunks[last].a1 + context, b1 = hunks[last].b1 + context;
		if (a0 < 0) a0 = 0;
		if (b0 < 0) b0 = 0;
		if (a1 > (long)A->n) a1 = A->n;
		if (b1 > (long)B->n) b1 = B->n;

		puts("***************");
		printf("*** %ld,%ld ****\n", a0 + 1, a1);
		bool any = false;
		for (size_t h = first; h <= last; h++)
			if (hunks[h].a1 > hunks[h].a0)
				any = true;
		if (any) {
			long i = a0;
			for (size_t h = first; h <= last; h++) {
				for (; i < hunks[h].a0; i++)
					print_line(' ', " ", A, i);
				char mark = hunks[h].b1 > hunks[h].b0 ? '!' : '-';
				for (; i < hunks[h].a1; i++)
					print_line(mark, " ", A, i);
			}
			for (; i < a1; i++)
				print_line(' ', " ", A, i);
		}
		printf("--- %ld,%ld ----\n", b0 + 1, b1);
		any = false;
		for (size_t h = first; h <= last; h++)
			if (hunks[h].b1 > hunks[h].b0)
				any = true;
		if (any) {
			long j = b0;
			for (size_t h = first; h <= last; h++) {
				for (; j < hunks[h].b0; j++)
					print_line(' ', " ", B, j);
				char mark = hunks[h].a1 > hunks[h].a0 ? '!' : '+';
				for (; j < hunks[h].b1; j++)
					print_line(mark, " ", B, j);
			}
			for (; j < b1; j++)
				print_line(' ', " ", B, j);
		}
		first = last + 1;
	}
}

static void free_file(struct file *f)
{
	free(f->data);
	free(f->line);
	free(f->len);
	free(f->hash);
}

static void diff_files(const char *p1, const char *p2)
{
	struct file a = { 0 }, b = { 0 };

	if (!load(&a, p1) || !load(&b, p2)) {
		status = 2;
		free_file(&a);
		free_file(&b);
		return;
	}
	A = &a;
	B = &b;
	deleted = calloc(a.n + 1, sizeof(bool));
	inserted = calloc(b.n + 1, sizeof(bool));
	size_t vsize = 2 * ((a.n + b.n + 1) / 2 + 2) + 1;
	vf = calloc(vsize, sizeof(long));
	vb = calloc(vsize, sizeof(long));
	if (!deleted || !inserted || !vf || !vb)
		err(2, NULL);

	compare(0, a.n, 0, b.n);
	collect_hunks();
	if (nhunks) {
		if (status == 0)
			status = 1;
		if (brief)
			printf("Files %s and %s differ\n", p1, p2);
		else if (format == UNIFIED)
			print_unified();
		else if (format == CONTEXT)
			print_context();
		else
			print_normal();
	}
	free(deleted);
	free(inserted);
	free(vf);
	free(vb);
	free(hunks);
	free_file(&a);
	free_file(&b);
}

static int cmp_names(const void *x, const void *y)
{
	return strcmp(*(char *const *)x, *(char *const *)y);
}

static char **list_dir(const char *path, size_t *n)
{
	DIR *d = opendir(path);
	struct dirent *e;
	char **v = NULL;
	size_t cap = 0;

	*n = 0;
	if (!d) {
		warn("%s", path);
		status = 2;
		return NULL;
	}
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		if (*n == cap && !(v = realloc(v, (cap = cap ? cap * 2 : 32) *
		    sizeof(char *))))
			err(2, NULL);
		if (!(v[(*n)++] = strdup(e->d_name)))
			err(2, NULL);
	}
	closedir(d);
	qsort(v, *n, sizeof(char *), cmp_names);
	return v;
}

static void diff_paths(const char *p1, const char *p2, bool top);

static void diff_dirs(const char *d1, const char *d2)
{
	size_t n1, n2, i = 0, j = 0;
	char **a = list_dir(d1, &n1), **b = list_dir(d2, &n2);
	char x[PATH_MAX], y[PATH_MAX];

	while (i < n1 || j < n2) {
		int c = i >= n1 ? 1 : j >= n2 ? -1 : strcmp(a[i], b[j]);
		if (c < 0) {
			printf("Only in %s: %s\n", d1, a[i++]);
			status |= 1;
		} else if (c > 0) {
			printf("Only in %s: %s\n", d2, b[j++]);
			status |= 1;
		} else {
			snprintf(x, sizeof(x), "%s/%s", d1, a[i++]);
			snprintf(y, sizeof(y), "%s/%s", d2, b[j++]);
			diff_paths(x, y, false);
		}
	}
	for (i = 0; i < n1; i++)
		free(a[i]);
	for (j = 0; j < n2; j++)
		free(b[j]);
	free(a);
	free(b);
}

static void diff_paths(const char *p1, const char *p2, bool top)
{
	struct stat s1, s2;
	bool d1 = strcmp(p1, "-") && stat(p1, &s1) == 0 && S_ISDIR(s1.st_mode);
	bool d2 = strcmp(p2, "-") && stat(p2, &s2) == 0 && S_ISDIR(s2.st_mode);
	char path[PATH_MAX];

	if (d1 && d2) {
		if (top || recursive)
			diff_dirs(p1, p2);
		else
			printf("Common subdirectories: %s and %s\n", p1, p2);
		return;
	}
	/* "diff file dir" compares with the file of the same name. */
	if (top && (d1 || d2)) {
		const char *file = d1 ? p2 : p1, *base = strrchr(file, '/');
		base = base ? base + 1 : file;
		snprintf(path, sizeof(path), "%s/%s", d1 ? p1 : p2, base);
		if (d1)
			p1 = path;
		else
			p2 = path;
	} else if (d1 || d2) {
		printf("File %s is a %s while file %s is a %s\n", p1,
		    d1 ? "directory" : "regular file", p2,
		    d2 ? "directory" : "regular file");
		status |= 1;
		return;
	}
	if (!top && format != NORMAL && !brief)
		printf("diff %s %s\n", p1, p2);
	diff_files(p1, p2);
}

int main(int argc, char **argv)
{
	int c;

	while ((c = getopt(argc, argv, "abcC:eiqruU:")) != -1) {
		switch (c) {
		case 'a': break;			/* all files are text */
		case 'b': ignore_space = true; break;
		case 'c': format = CONTEXT; break;
		case 'C': format = CONTEXT; context = atoi(optarg); break;
		case 'i': ignore_case = true; break;
		case 'q': brief = true; break;
		case 'r': recursive = true; break;
		case 'u': format = UNIFIED; break;
		case 'U': format = UNIFIED; context = atoi(optarg); break;
		default:
			fprintf(stderr, "usage: diff [-abiqr] [-c | -C n | -u | -U n]"
			    " file1 file2\n");
			return 2;
		}
	}
	if (argc - optind != 2) {
		fprintf(stderr, "usage: diff [-abiqr] [-c | -C n | -u | -U n]"
		    " file1 file2\n");
		return 2;
	}
	diff_paths(argv[optind], argv[optind + 1], true);
	if (fflush(stdout))
		return 2;
	return status;
}
