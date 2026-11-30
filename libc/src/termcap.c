/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Terminal capabilities: termcap (tgetent, tgoto, ...) and the terminfo
 * low-level calls (setupterm, tigetstr, tparm, ...) over one built-in
 * description.
 *
 * Kestrel's console implements the ANSI/VT100 subset listed below, and
 * so does every xterm-like emulator, so one description serves all the
 * terminal names we accept.  Parameterised strings are stored in both
 * dialects: termcap (%d, %i) for tgoto() and terminfo (%p1%d) for tparm().
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <term.h>
#include <unistd.h>

char PC;
char *UP;
char *BC;
short ospeed;

struct terminal {
	const char	*name;
};

static struct terminal the_terminal;
TERMINAL *cur_term;

enum kind { BOOL, NUM, STR };

struct cap {
	const char	*tc;		/* termcap name */
	const char	*ti;		/* terminfo name */
	enum kind	kind;
	int		num;
	const char	*str;		/* termcap form */
	const char	*tistr;		/* terminfo form, if different */
};

static const struct cap caps[] = {
	{ "am", "am",    BOOL, 1, NULL, NULL },
	{ "km", "km",    BOOL, 1, NULL, NULL },
	{ "ms", "msgr",  BOOL, 1, NULL, NULL },
	{ "co", "cols",  NUM, 80, NULL, NULL },
	{ "li", "lines", NUM, 25, NULL, NULL },
	{ "it", "it",    NUM, 8, NULL, NULL },
	{ "Co", "colors", NUM, 8, NULL, NULL },
	{ "pa", "pairs", NUM, 64, NULL, NULL },

	{ "cl", "clear", STR, 0, "\033[H\033[J", NULL },
	{ "cm", "cup",   STR, 0, "\033[%i%d;%dH", "\033[%i%p1%d;%p2%dH" },
	{ "ho", "home",  STR, 0, "\033[H", NULL },
	{ "ce", "el",    STR, 0, "\033[K", NULL },
	{ "cd", "ed",    STR, 0, "\033[J", NULL },
	{ "up", "cuu1",  STR, 0, "\033[A", NULL },
	{ "do", "cud1",  STR, 0, "\n", NULL },
	{ "nd", "cuf1",  STR, 0, "\033[C", NULL },
	{ "le", "cub1",  STR, 0, "\b", NULL },
	{ "bc", NULL,    STR, 0, "\b", NULL },
	{ "UP", "cuu",   STR, 0, "\033[%dA", "\033[%p1%dA" },
	{ "DO", "cud",   STR, 0, "\033[%dB", "\033[%p1%dB" },
	{ "RI", "cuf",   STR, 0, "\033[%dC", "\033[%p1%dC" },
	{ "LE", "cub",   STR, 0, "\033[%dD", "\033[%p1%dD" },
	{ "cr", "cr",    STR, 0, "\r", NULL },
	{ "sf", "ind",   STR, 0, "\n", NULL },
	{ "bl", "bel",   STR, 0, "\a", NULL },
	{ "ta", "ht",    STR, 0, "\t", NULL },
	{ "so", "smso",  STR, 0, "\033[7m", NULL },
	{ "se", "rmso",  STR, 0, "\033[27m", NULL },
	{ "mr", "rev",   STR, 0, "\033[7m", NULL },
	{ "md", "bold",  STR, 0, "\033[1m", NULL },
	{ "me", "sgr0",  STR, 0, "\033[0m", NULL },
	{ "AF", "setaf", STR, 0, "\033[3%dm", "\033[3%p1%dm" },
	{ "AB", "setab", STR, 0, "\033[4%dm", "\033[4%p1%dm" },
	{ "op", "op",    STR, 0, "\033[39;49m", NULL },
	{ "ku", "kcuu1", STR, 0, "\033[A", NULL },
	{ "kd", "kcud1", STR, 0, "\033[B", NULL },
	{ "kr", "kcuf1", STR, 0, "\033[C", NULL },
	{ "kl", "kcub1", STR, 0, "\033[D", NULL },
	{ "kh", "khome", STR, 0, "\033[H", NULL },
	{ "@7", "kend",  STR, 0, "\033[F", NULL },
	{ "kD", "kdch1", STR, 0, "\033[3~", NULL },
	{ "kb", "kbs",   STR, 0, "\177", NULL },
};

/* Terminal types that understand the capabilities above. */
static const char *const known[] = {
	"kestrel", "vt100", "vt102", "vt220", "ansi", "xterm", "xterm-color",
	"xterm-256color", "linux", "screen", "tmux", "rxvt", NULL,
};

static bool loaded;

static bool load(const char *name)
{
	if (!name)
		name = getenv("TERM");
	if (!name || !*name)
		return false;
	for (int i = 0; known[i]; i++) {
		if (strcmp(name, known[i]) == 0) {
			the_terminal.name = known[i];
			cur_term = &the_terminal;
			loaded = true;
			BC = "\b";
			UP = "\033[A";
			return true;
		}
	}
	return false;
}

static const struct cap *lookup(const char *name, bool terminfo)
{
	if (!loaded)
		return NULL;
	for (size_t i = 0; i < sizeof(caps) / sizeof(caps[0]); i++) {
		const char *n = terminfo ? caps[i].ti : caps[i].tc;
		if (n && strcmp(n, name) == 0)
			return &caps[i];
	}
	return NULL;
}

/* -------------------------------------------------------------- termcap */

int tgetent(char *bp, const char *name)
{
	if (!load(name))
		return 0;
	if (bp)
		snprintf(bp, 1024, "%s|built-in description:", the_terminal.name);
	return 1;
}

int tgetflag(const char *id)
{
	const struct cap *c = lookup(id, false);

	return c && c->kind == BOOL;
}

int tgetnum(const char *id)
{
	const struct cap *c = lookup(id, false);

	return c && c->kind == NUM ? c->num : -1;
}

char *tgetstr(const char *id, char **area)
{
	const struct cap *c = lookup(id, false);

	if (!c || c->kind != STR)
		return NULL;
	if (area && *area) {
		char *r = strcpy(*area, c->str);
		*area += strlen(c->str) + 1;
		return r;
	}
	return (char *)c->str;
}

/*
 * Expand a termcap cursor-motion string.  The arguments are consumed row
 * first, then column, unless %r swaps them.
 */
char *tgoto(const char *cap, int col, int row)
{
	static char buf[64];
	int args[2] = { row, col }, ai = 0;
	size_t n = 0;

	if (!cap)
		return "OOPS";
	for (const char *p = cap; *p && n < sizeof(buf) - 8; p++) {
		if (*p != '%') {
			buf[n++] = *p;
			continue;
		}
		int v = ai < 2 ? args[ai] : 0;
		switch (*++p) {
		case 'd':
			n += snprintf(buf + n, sizeof(buf) - n, "%d", v);
			ai++;
			break;
		case '2':
			n += snprintf(buf + n, sizeof(buf) - n, "%02d", v);
			ai++;
			break;
		case '3':
			n += snprintf(buf + n, sizeof(buf) - n, "%03d", v);
			ai++;
			break;
		case '.':
			buf[n++] = (char)v;
			ai++;
			break;
		case '+':
			buf[n++] = (char)(v + *++p);
			ai++;
			break;
		case '>':
			if (v > p[1])
				args[ai] += p[2];
			p += 2;
			break;
		case 'r': {
			int t = args[0];
			args[0] = args[1];
			args[1] = t;
			break;
		}
		case 'i':
			args[0]++;
			args[1]++;
			break;
		case '%':
			buf[n++] = '%';
			break;
		default:
			return "OOPS";
		}
	}
	buf[n] = '\0';
	return buf;
}

/* Output a capability, skipping termcap and terminfo padding specs. */
int tputs(const char *str, int affcnt, int (*out)(int))
{
	(void)affcnt;
	if (!str)
		return ERR;
	while ((*str >= '0' && *str <= '9') || *str == '.' || *str == '*')
		str++;
	for (; *str; str++) {
		if (str[0] == '$' && str[1] == '<') {
			const char *end = strchr(str, '>');
			if (end) {
				str = end;
				continue;
			}
		}
		out((unsigned char)*str);
	}
	return OK;
}

/* ------------------------------------------------------------- terminfo */

int setupterm(const char *term, int fd, int *errret)
{
	(void)fd;
	if (load(term)) {
		if (errret)
			*errret = 1;
		return OK;
	}
	if (errret) {
		*errret = 0;
		return ERR;
	}
	fprintf(stderr, "'%s': unknown terminal type.\n",
	    term ? term : getenv("TERM") ? getenv("TERM") : "");
	exit(1);
}

int del_curterm(TERMINAL *t)
{
	(void)t;
	cur_term = NULL;
	loaded = false;
	return OK;
}

char *tigetstr(const char *name)
{
	const struct cap *c = lookup(name, true);

	if (!c)
		return NULL;
	if (c->kind != STR)
		return (char *)-1;
	return (char *)(c->tistr ? c->tistr : c->str);
}

int tigetnum(const char *name)
{
	const struct cap *c = lookup(name, true);

	if (!c)
		return -2;
	return c->kind == NUM ? c->num : -2;
}

int tigetflag(const char *name)
{
	const struct cap *c = lookup(name, true);

	if (!c)
		return -1;
	return c->kind == BOOL ? 1 : 0;
}

/*
 * Instantiate a terminfo string: %p1-%p9 push parameters; %d %c %s pop
 * and print; %i increments the first two; %{n} and %'c' push constants;
 * %+ %- %* %/ %m %& %| %^ %= %> %< %! %~ %A %O are stack arithmetic; and
 * %? %t %e %; are conditionals.
 */
static char *vtparm(const char *str, va_list ap)
{
	static char buf[256];
	long params[9], stack[16];
	int sp = 0;
	size_t n = 0;

	for (int i = 0; i < 9; i++)
		params[i] = va_arg(ap, long);
	if (!str)
		return NULL;

#define PUSH(v)	do { if (sp < 16) stack[sp++] = (v); } while (0)
#define POP()	(sp > 0 ? stack[--sp] : 0)

	for (const char *p = str; *p && n < sizeof(buf) - 16; p++) {
		if (*p != '%') {
			buf[n++] = *p;
			continue;
		}
		p++;
		long a, b;
		switch (*p) {
		case '%': buf[n++] = '%'; break;
		case 'd': n += snprintf(buf + n, sizeof(buf) - n, "%ld", POP()); break;
		case 'c': buf[n++] = (char)POP(); break;
		case 's': n += snprintf(buf + n, sizeof(buf) - n, "%s",
			      (const char *)POP()); break;
		case 'p': PUSH(params[(p[1] - '1') & 7]); p++; break;
		case 'i': params[0]++; params[1]++; break;
		case '\'': PUSH(p[1]); p += 2; break;
		case '{': {
			long v = strtol(p + 1, (char **)&p, 10);
			PUSH(v);
			break;
		}
		case '+': b = POP(); a = POP(); PUSH(a + b); break;
		case '-': b = POP(); a = POP(); PUSH(a - b); break;
		case '*': b = POP(); a = POP(); PUSH(a * b); break;
		case '/': b = POP(); a = POP(); PUSH(b ? a / b : 0); break;
		case 'm': b = POP(); a = POP(); PUSH(b ? a % b : 0); break;
		case '&': b = POP(); a = POP(); PUSH(a & b); break;
		case '|': b = POP(); a = POP(); PUSH(a | b); break;
		case '^': b = POP(); a = POP(); PUSH(a ^ b); break;
		case '=': b = POP(); a = POP(); PUSH(a == b); break;
		case '>': b = POP(); a = POP(); PUSH(a > b); break;
		case '<': b = POP(); a = POP(); PUSH(a < b); break;
		case 'A': b = POP(); a = POP(); PUSH(a && b); break;
		case 'O': b = POP(); a = POP(); PUSH(a || b); break;
		case '!': a = POP(); PUSH(!a); break;
		case '~': a = POP(); PUSH(~a); break;
		case '?':
		case ';':
			break;
		case 't':
			if (!POP()) {
				/* Skip to the matching %e or %; at this level. */
				int depth = 0;
				for (p++; *p; p++) {
					if (*p != '%' || !p[1])
						continue;
					p++;
					if (*p == '?')
						depth++;
					else if (*p == ';' && depth-- == 0)
						break;
					else if (*p == 'e' && depth == 0)
						break;
				}
				if (!*p)
					p--;
			}
			break;
		case 'e': {
			/* Reached after a true branch: skip to the matching %;. */
			int depth = 0;
			for (p++; *p; p++) {
				if (*p != '%' || !p[1])
					continue;
				p++;
				if (*p == '?')
					depth++;
				else if (*p == ';' && depth-- == 0)
					break;
			}
			if (!*p)
				p--;
			break;
		}
		default:
			break;
		}
	}
#undef PUSH
#undef POP
	buf[n] = '\0';
	return buf;
}

char *tparm(const char *str, ...)
{
	va_list ap;
	char *r;

	va_start(ap, str);
	r = vtparm(str, ap);
	va_end(ap);
	return r;
}

char *tiparm(const char *str, ...)
{
	va_list ap;
	char *r;

	va_start(ap, str);
	r = vtparm(str, ap);
	va_end(ap);
	return r;
}

static int put_stdout(int c)
{
	return putchar(c);
}

int putp(const char *str)
{
	return tputs(str, 1, put_stdout);
}
