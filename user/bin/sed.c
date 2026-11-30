/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * sed - stream editor.
 *
 * Implements the POSIX command set: { } ! s y d D p P n N g G h H x
 * a i c = q l r w b t : and #, with line-number, '$', and /regex/
 * addresses and address ranges.  -E selects extended regexes.
 */
#include <ctype.h>
#include <err.h>
#include <regex.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum addr_type { A_NONE, A_LINE, A_LAST, A_REGEX };

struct addr {
	enum addr_type	type;
	long		line;
	regex_t		*re;
};

struct cmd {
	struct addr	a1, a2;
	bool		negate;
	bool		in_range;
	char		name;
	/* s */
	regex_t		*re;
	char		*replacement;
	bool		global, print;
	int		occurrence;
	FILE		*wfile;
	/* y */
	unsigned char	map[256];
	/* a i c r w b t : */
	char		*text;
	/* { and b/t: index of the target */
	size_t		jump;
};

static struct cmd *cmds;
static size_t ncmds, capcmds;
static int cflags;
static bool quiet;

struct buf {
	char	*s;
	size_t	len, cap;
};

static struct buf pattern, hold;
static regex_t *last_re;

/* Text queued by 'a' and 'r' for the end of the cycle. */
static char **append_queue;
static size_t nappend;
static bool *append_is_file;

static void buf_set(struct buf *b, const char *s, size_t len)
{
	if (len + 1 > b->cap) {
		b->cap = len + 64;
		b->s = realloc(b->s, b->cap);
		if (!b->s)
			err(2, NULL);
	}
	memcpy(b->s, s, len);
	b->s[len] = '\0';
	b->len = len;
}

static void buf_append(struct buf *b, const char *s, size_t len)
{
	if (b->len + len + 1 > b->cap) {
		b->cap = (b->len + len) * 2 + 64;
		b->s = realloc(b->s, b->cap);
		if (!b->s)
			err(2, NULL);
	}
	memcpy(b->s + b->len, s, len);
	b->len += len;
	b->s[b->len] = '\0';
}

/* ------------------------------------------------------------- parsing */

static const char *script;	/* the script being compiled */

static _Noreturn void bad(const char *msg)
{
	errx(1, "%s at '%.*s'", msg, (int)strcspn(script, "\n"), script);
}

/* Read a delimited string such as the parts of s/re/repl/. */
static char *delimited(char delim, bool is_regex)
{
	size_t cap = 64, n = 0;
	char *out = malloc(cap);

	if (!out)
		err(2, NULL);
	for (;;) {
		char c = *script;
		if (!c)
			bad("unterminated command");
		script++;
		if (c == delim)
			break;
		if (n + 3 > cap && !(out = realloc(out, cap *= 2)))
			err(2, NULL);
		if (c == '\\' && *script) {
			char e = *script++;
			if (e == delim && delim != '\n') {
				out[n++] = e;
			} else if (e == 'n' && is_regex) {
				out[n++] = '\n';
			} else {
				out[n++] = '\\';
				out[n++] = e;
			}
			continue;
		}
		/* Inside a bracket expression the delimiter is literal. */
		if (is_regex && c == '[') {
			out[n++] = c;
			if (*script == '^')
				out[n++] = *script++;
			if (*script == ']')
				out[n++] = *script++;
			while (*script && *script != ']') {
				if (n + 3 > cap && !(out = realloc(out, cap *= 2)))
					err(2, NULL);
				out[n++] = *script++;
			}
			continue;
		}
		out[n++] = c;
	}
	out[n] = '\0';
	return out;
}

static regex_t *compile(const char *text, int extra)
{
	if (!*text) {
		/* An empty regex means the last one used. */
		return NULL;
	}
	regex_t *re = malloc(sizeof(*re));
	if (!re)
		err(2, NULL);
	int e = regcomp(re, text, cflags | extra);
	if (e) {
		char msg[128];
		regerror(e, re, msg, sizeof(msg));
		errx(1, "%s: %s", text, msg);
	}
	return re;
}

static void skip_space(void)
{
	while (*script == ' ' || *script == '\t')
		script++;
}

static bool parse_addr(struct addr *a)
{
	if (isdigit((unsigned char)*script)) {
		a->type = A_LINE;
		a->line = strtol(script, (char **)&script, 10);
		return true;
	}
	if (*script == '$') {
		a->type = A_LAST;
		script++;
		return true;
	}
	if (*script == '/' || *script == '\\') {
		char delim = *script == '\\' ? script[1] : '/';
		script += *script == '\\' ? 2 : 1;
		char *pat = delimited(delim, true);
		int extra = 0;
		while (*script == 'I') {
			extra |= REG_ICASE;
			script++;
		}
		a->type = A_REGEX;
		a->re = compile(pat, extra);
		free(pat);
		return true;
	}
	return false;
}

/* Text for a, i, c: "a\<newline>text" or the GNU-style "a text". */
static char *read_text(void)
{
	size_t cap = 64, n = 0;
	char *out = malloc(cap);

	if (!out)
		err(2, NULL);
	skip_space();
	if (*script == '\\') {
		script++;
		if (*script == '\n')
			script++;
	}
	while (*script && *script != '\n') {
		if (n + 2 > cap && !(out = realloc(out, cap *= 2)))
			err(2, NULL);
		if (*script == '\\' && script[1]) {
			script++;
			/* An escaped newline continues the text. */
		}
		out[n++] = *script++;
	}
	out[n] = '\0';
	return out;
}

static char *read_label(void)
{
	skip_space();
	size_t n = strcspn(script, ";\n");
	while (n && (script[n - 1] == ' ' || script[n - 1] == '\t'))
		n--;
	char *label = strndup(script, n);
	if (!label)
		err(2, NULL);
	script += strcspn(script, ";\n");
	return label;
}

static struct cmd *new_cmd(void)
{
	if (ncmds == capcmds) {
		capcmds = capcmds ? capcmds * 2 : 32;
		cmds = realloc(cmds, capcmds * sizeof(*cmds));
		if (!cmds)
			err(2, NULL);
	}
	struct cmd *c = &cmds[ncmds++];
	memset(c, 0, sizeof(*c));
	return c;
}

static void compile_script(const char *text)
{
	static size_t open_braces[64];
	static int depth;

	script = text;
	for (;;) {
		while (*script && strchr(" \t\n;", *script))
			script++;
		if (!*script)
			break;
		if (*script == '#') {
			script += strcspn(script, "\n");
			continue;
		}

		struct cmd *c = new_cmd();
		if (parse_addr(&c->a1)) {
			skip_space();
			if (*script == ',') {
				script++;
				skip_space();
				if (!parse_addr(&c->a2))
					bad("expected an address after ','");
			}
		}
		skip_space();
		while (*script == '!') {
			c->negate = true;
			script++;
			skip_space();
		}
		c->name = *script++;

		switch (c->name) {
		case '{':
			if (depth == 64)
				bad("too many nested blocks");
			open_braces[depth++] = ncmds - 1;
			continue;
		case '}':
			if (depth == 0)
				bad("unexpected '}'");
			cmds[open_braces[--depth]].jump = ncmds;
			break;
		case 's': {
			char delim = *script++;
			if (!delim || delim == '\n' || delim == '\\')
				bad("bad delimiter");
			char *pat = delimited(delim, true);
			c->replacement = delimited(delim, false);
			int extra = 0;
			for (;;) {
				if (*script == 'g') {
					c->global = true;
				} else if (*script == 'p') {
					c->print = true;
				} else if (*script == 'I' || *script == 'i') {
					extra |= REG_ICASE;
				} else if (isdigit((unsigned char)*script)) {
					c->occurrence = strtol(script,
					    (char **)&script, 10);
					continue;
				} else if (*script == 'w') {
					script++;
					char *path = read_label();
					c->wfile = fopen(path, "w");
					if (!c->wfile)
						err(1, "%s", path);
					free(path);
					break;
				} else {
					break;
				}
				script++;
			}
			c->re = compile(pat, extra);
			free(pat);
			break;
		}
		case 'y': {
			char delim = *script++;
			char *from = delimited(delim, false);
			char *to = delimited(delim, false);
			if (strlen(from) != strlen(to))
				bad("y strings differ in length");
			for (int i = 0; i < 256; i++)
				c->map[i] = i;
			for (size_t i = 0; from[i]; i++)
				c->map[(unsigned char)from[i]] = to[i];
			free(from);
			free(to);
			break;
		}
		case 'a':
		case 'i':
		case 'c':
			c->text = read_text();
			break;
		case 'r':
		case 'w':
		case 'b':
		case 't':
		case ':':
			c->text = read_label();
			if (c->name == ':' && !*c->text)
				bad("missing label");
			if (c->name == 'w' && !(c->wfile = fopen(c->text, "w")))
				err(1, "%s", c->text);
			break;
		case 'd': case 'D': case 'g': case 'G': case 'h': case 'H':
		case 'l': case 'n': case 'N': case 'p': case 'P': case 'q':
		case 'x': case '=':
			break;
		default:
			script--;
			bad("unknown command");
		}
	}
	if (depth)
		bad("unmatched '{'");
}

/* Resolve branch targets once all labels are known. */
static void link_labels(void)
{
	for (size_t i = 0; i < ncmds; i++) {
		if (cmds[i].name != 'b' && cmds[i].name != 't')
			continue;
		if (!*cmds[i].text) {
			cmds[i].jump = ncmds;	/* to the end of the script */
			continue;
		}
		size_t j;
		for (j = 0; j < ncmds; j++)
			if (cmds[j].name == ':' &&
			    strcmp(cmds[j].text, cmds[i].text) == 0)
				break;
		if (j == ncmds)
			errx(1, "can't find label '%s'", cmds[i].text);
		cmds[i].jump = j;
	}
}

/* ----------------------------------------------------------- execution */

static FILE *in;
static char **files;
static int nfiles, file_index;
static long lineno;
static bool last_line;
static char *next_line;
static size_t next_cap;
static ssize_t next_len = -1;

static bool open_next_file(void)
{
	while (file_index < nfiles) {
		const char *name = files[file_index++];
		if (strcmp(name, "-") == 0) {
			in = stdin;
			return true;
		}
		in = fopen(name, "r");
		if (in)
			return true;
		warn("%s", name);
	}
	return false;
}

/* Read ahead one line so that '$' can be recognised. */
static void prefetch(void)
{
	for (;;) {
		if (in && (next_len = getline(&next_line, &next_cap, in)) >= 0)
			return;
		if (in && in != stdin)
			fclose(in);
		in = NULL;
		if (!open_next_file()) {
			next_len = -1;
			return;
		}
	}
}

static bool read_line(struct buf *b, bool append)
{
	if (next_len < 0)
		return false;
	size_t len = next_len;
	if (len && next_line[len - 1] == '\n')
		len--;
	if (append) {
		buf_append(b, "\n", 1);
		buf_append(b, next_line, len);
	} else {
		buf_set(b, next_line, len);
	}
	lineno++;
	prefetch();
	last_line = next_len < 0;
	return true;
}

static bool match_re(regex_t *re, const char *s, size_t n, regmatch_t *m,
    int eflags)
{
	if (!re)
		re = last_re;
	if (!re)
		errx(1, "no previous regular expression");
	last_re = re;
	return regexec(re, s, n, m, eflags) == 0;
}

static bool addr_matches(struct addr *a)
{
	switch (a->type) {
	case A_LINE:
		return lineno == a->line;
	case A_LAST:
		return last_line;
	case A_REGEX:
		return match_re(a->re, pattern.s, 0, NULL, 0);
	default:
		return true;
	}
}

static bool selected(struct cmd *c)
{
	bool r;

	if (c->a1.type == A_NONE) {
		r = true;
	} else if (c->a2.type == A_NONE) {
		r = addr_matches(&c->a1);
	} else if (c->in_range) {
		/* The range ends at a2; a line number already past ends it. */
		if (c->a2.type == A_LINE && lineno > c->a2.line) {
			c->in_range = false;
			r = false;
		} else {
			r = true;
			if (addr_matches(&c->a2))
				c->in_range = false;
		}
	} else if (addr_matches(&c->a1)) {
		r = true;
		c->in_range = !(c->a2.type == A_LINE && c->a2.line <= lineno);
	} else {
		r = false;
	}
	return r != c->negate;
}

static void output(FILE *f, const char *s, size_t len)
{
	fwrite(s, 1, len, f);
	putc('\n', f);
}

static void list_line(const char *s, size_t len)
{
	int col = 0;

	for (size_t i = 0; i < len; i++) {
		char tmp[8];
		unsigned char c = s[i];
		const char *esc = NULL;
		switch (c) {
		case '\\': esc = "\\\\"; break;
		case '\a': esc = "\\a"; break;
		case '\b': esc = "\\b"; break;
		case '\f': esc = "\\f"; break;
		case '\n': esc = "\\n"; break;
		case '\r': esc = "\\r"; break;
		case '\t': esc = "\\t"; break;
		case '\v': esc = "\\v"; break;
		}
		if (!esc && !isprint(c)) {
			snprintf(tmp, sizeof(tmp), "\\%03o", c);
			esc = tmp;
		}
		size_t w = esc ? strlen(esc) : 1;
		if (col + w > 69) {
			fputs("\\\n", stdout);
			col = 0;
		}
		if (esc)
			fputs(esc, stdout);
		else
			putchar(c);
		col += w;
	}
	fputs("$\n", stdout);
}

static bool substitute(struct cmd *c)
{
	regmatch_t m[10];
	struct buf out = { 0 };
	const char *s = pattern.s;
	size_t pos = 0;
	int count = 0;
	bool did = false;

	buf_set(&out, "", 0);
	while (pos <= pattern.len &&
	    match_re(c->re, s + pos, 10, m, pos ? REG_NOTBOL : 0)) {
		count++;
		size_t so = pos + m[0].rm_so, eo = pos + m[0].rm_eo;
		bool replace = c->occurrence ? count == c->occurrence :
		    (c->global || count == 1);

		buf_append(&out, s + pos, so - pos);
		if (replace) {
			did = true;
			for (const char *r = c->replacement; *r; r++) {
				if (*r == '&') {
					buf_append(&out, s + so, eo - so);
				} else if (*r == '\\' && r[1] >= '0' && r[1] <= '9') {
					int g = *++r - '0';
					if (m[g].rm_so >= 0)
						buf_append(&out, s + pos + m[g].rm_so,
						    m[g].rm_eo - m[g].rm_so);
				} else if (*r == '\\' && r[1] == 'n') {
					buf_append(&out, "\n", 1);
					r++;
				} else if (*r == '\\' && r[1]) {
					buf_append(&out, ++r, 1);
				} else {
					buf_append(&out, r, 1);
				}
			}
		} else {
			buf_append(&out, s + so, eo - so);
		}
		if (eo == so) {
			/* Empty match: copy one character and move on. */
			if (eo < pattern.len)
				buf_append(&out, s + eo, 1);
			pos = eo + 1;
		} else {
			pos = eo;
		}
		if (!c->global && (!c->occurrence || count >= c->occurrence))
			break;
	}
	if (!did) {
		free(out.s);
		return false;
	}
	if (pos < pattern.len)
		buf_append(&out, s + pos, pattern.len - pos);
	free(pattern.s);
	pattern = out;
	return true;
}

static void flush_appends(void)
{
	for (size_t i = 0; i < nappend; i++) {
		if (!append_is_file[i]) {
			puts(append_queue[i]);
			continue;
		}
		FILE *f = fopen(append_queue[i], "r");
		if (!f)
			continue;
		char buf[4096];
		size_t n;
		while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
			fwrite(buf, 1, n, stdout);
		fclose(f);
	}
	nappend = 0;
}

static void queue_append(char *text, bool is_file)
{
	append_queue = realloc(append_queue, (nappend + 1) * sizeof(char *));
	append_is_file = realloc(append_is_file, (nappend + 1) * sizeof(bool));
	if (!append_queue || !append_is_file)
		err(2, NULL);
	append_queue[nappend] = text;
	append_is_file[nappend++] = is_file;
}

static int run(void)
{
	bool replaced = false;

	prefetch();
	while (read_line(&pattern, false)) {
		bool autoprint = !quiet, restart = false;
		replaced = false;
	cycle:
		for (size_t pc = 0; pc < ncmds; pc++) {
			struct cmd *c = &cmds[pc];
			if (c->name == ':' || c->name == '}')
				continue;
			if (!selected(c)) {
				if (c->name == '{')
					pc = c->jump - 1;
				continue;
			}
			switch (c->name) {
			case '{':
				break;
			case 'a':
				queue_append(c->text, false);
				break;
			case 'b':
				pc = c->jump - 1;
				break;
			case 'c':
				/* For a range, print the text at its end only. */
				if (c->a2.type == A_NONE || !c->in_range)
					puts(c->text);
				goto delete;
			case 'd':
				goto delete;
			case 'D': {
				char *nl = memchr(pattern.s, '\n', pattern.len);
				if (!nl)
					goto delete;
				size_t skip = nl - pattern.s + 1;
				memmove(pattern.s, nl + 1, pattern.len - skip + 1);
				pattern.len -= skip;
				restart = true;
				goto delete;
			}
			case 'g':
				buf_set(&pattern, hold.s ? hold.s : "", hold.len);
				break;
			case 'G':
				buf_append(&pattern, "\n", 1);
				buf_append(&pattern, hold.s ? hold.s : "", hold.len);
				break;
			case 'h':
				buf_set(&hold, pattern.s, pattern.len);
				break;
			case 'H':
				if (!hold.s)
					buf_set(&hold, "", 0);
				buf_append(&hold, "\n", 1);
				buf_append(&hold, pattern.s, pattern.len);
				break;
			case 'i':
				puts(c->text);
				break;
			case 'l':
				list_line(pattern.s, pattern.len);
				break;
			case 'n':
				if (!quiet)
					output(stdout, pattern.s, pattern.len);
				flush_appends();
				if (!read_line(&pattern, false))
					goto quit_noprint;
				break;
			case 'N':
				flush_appends();
				if (!read_line(&pattern, true))
					goto end_cycle;
				break;
			case 'p':
				output(stdout, pattern.s, pattern.len);
				break;
			case 'P': {
				char *nl = memchr(pattern.s, '\n', pattern.len);
				output(stdout, pattern.s, nl ? (size_t)(nl - pattern.s) :
				    pattern.len);
				break;
			}
			case 'q':
				if (autoprint)
					output(stdout, pattern.s, pattern.len);
				flush_appends();
				return 0;
			case 'r':
				queue_append(c->text, true);
				break;
			case 's':
				if (substitute(c)) {
					replaced = true;
					if (c->print)
						output(stdout, pattern.s, pattern.len);
					if (c->wfile)
						output(c->wfile, pattern.s, pattern.len);
				}
				break;
			case 't':
				if (replaced) {
					replaced = false;
					pc = c->jump - 1;
				}
				break;
			case 'w':
				output(c->wfile, pattern.s, pattern.len);
				break;
			case 'x': {
				struct buf t = pattern;
				pattern = hold;
				hold = t;
				if (!pattern.s)
					buf_set(&pattern, "", 0);
				break;
			}
			case 'y':
				for (size_t i = 0; i < pattern.len; i++)
					pattern.s[i] = c->map[(unsigned char)pattern.s[i]];
				break;
			case '=':
				printf("%ld\n", lineno);
				break;
			}
		}
	end_cycle:
		if (autoprint)
			output(stdout, pattern.s, pattern.len);
	delete:
		flush_appends();
		if (restart) {
			restart = false;
			goto cycle;
		}
	}
	return 0;
quit_noprint:
	flush_appends();
	return 0;
}

int main(int argc, char **argv)
{
	bool have_script = false;
	int c;

	while ((c = getopt(argc, argv, "nEre:f:")) != -1) {
		switch (c) {
		case 'n':
			quiet = true;
			break;
		case 'E':
		case 'r':
			cflags |= REG_EXTENDED;
			break;
		case 'e':
			compile_script(optarg);
			have_script = true;
			break;
		case 'f': {
			FILE *f = fopen(optarg, "r");
			if (!f)
				err(1, "%s", optarg);
			struct buf text = { 0 };
			char chunk[4096];
			size_t n;
			buf_set(&text, "", 0);
			while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0)
				buf_append(&text, chunk, n);
			fclose(f);
			compile_script(text.s);
			have_script = true;
			break;
		}
		default:
			fprintf(stderr, "usage: sed [-nE] script [file...]\n"
			    "       sed [-nE] -e script... [-f file] [file...]\n");
			return 1;
		}
	}
	if (!have_script) {
		if (optind >= argc) {
			fprintf(stderr, "usage: sed [-nE] script [file...]\n");
			return 1;
		}
		compile_script(argv[optind++]);
	}
	link_labels();

	static char *stdin_only[] = { "-" };
	files = optind < argc ? argv + optind : stdin_only;
	nfiles = optind < argc ? argc - optind : 1;
	int status = run();
	if (fflush(stdout))
		status = 1;
	return status;
}
