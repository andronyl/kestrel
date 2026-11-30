/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * POSIX regular expressions, basic and extended.
 *
 * Patterns compile to a tree that is matched by recursive backtracking
 * with explicit continuations.  This finds the leftmost match, but among
 * matches starting at the same place it prefers the one a Perl-style
 * engine would (greedy, first alternative) rather than the POSIX
 * leftmost-longest one.  The difference only shows in which text the
 * subexpressions report, not in whether a line matches.
 *
 * Supported: . [] [^] [:class:] * + ? {m,n} | () ^ $ and \1-\9.  In BREs
 * the GNU extensions \+ \? and \| are accepted too.
 */
#include <ctype.h>
#include <regex.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define MAX_GROUPS	10
#define REP_INF		-1

enum ntype { N_CHAR, N_ANY, N_SET, N_BOL, N_EOL, N_GROUP, N_ALT, N_REP,
	N_BACKREF };

struct node {
	enum ntype	type;
	struct node	*next;		/* rest of the sequence */
	union {
		unsigned char	c;
		unsigned char	*set;	/* 256-entry membership table */
		struct {
			struct node	*child;
			int		index;
		} group;
		struct {
			struct node	**alts;
			int		n;
		} alt;
		struct {
			struct node	*child;
			int		min, max;
		} rep;
		int	backref;
	};
};

struct prog {
	struct node	*root;
	int		ngroups;
	int		cflags;
	/* Every allocation, so regfree() can release them. */
	void		**allocs;
	size_t		nallocs, capallocs;
};

/* ------------------------------------------------------------- parsing */

struct parser {
	const char	*s;
	bool		ere;
	bool		icase;
	struct prog	*prog;
	int		error;
	int		open_groups;
};

static void *palloc(struct parser *p, size_t n)
{
	struct prog *g = p->prog;
	void *m;

	if (p->error)
		return NULL;
	if (g->nallocs == g->capallocs) {
		size_t cap = g->capallocs ? g->capallocs * 2 : 32;
		void **v = realloc(g->allocs, cap * sizeof(void *));
		if (!v) {
			p->error = REG_ESPACE;
			return NULL;
		}
		g->allocs = v;
		g->capallocs = cap;
	}
	m = calloc(1, n);
	if (!m) {
		p->error = REG_ESPACE;
		return NULL;
	}
	g->allocs[g->nallocs++] = m;
	return m;
}

static struct node *new_node(struct parser *p, enum ntype type)
{
	struct node *n = palloc(p, sizeof(*n));

	if (n)
		n->type = type;
	return n;
}

static struct node *char_node(struct parser *p, unsigned char c)
{
	if (p->icase && isalpha(c)) {
		struct node *n = new_node(p, N_SET);
		if (n && (n->set = palloc(p, 256))) {
			n->set[tolower(c)] = 1;
			n->set[toupper(c)] = 1;
		}
		return n;
	}
	struct node *n = new_node(p, N_CHAR);
	if (n)
		n->c = c;
	return n;
}

static bool class_member(const char *name, size_t len, int c)
{
	static const struct {
		const char *name;
		int (*fn)(int);
	} classes[] = {
		{ "alnum", isalnum }, { "alpha", isalpha }, { "blank", isblank },
		{ "cntrl", iscntrl }, { "digit", isdigit }, { "graph", isgraph },
		{ "lower", islower }, { "print", isprint }, { "punct", ispunct },
		{ "space", isspace }, { "upper", isupper }, { "xdigit", isxdigit },
	};

	for (size_t i = 0; i < sizeof(classes) / sizeof(classes[0]); i++)
		if (strlen(classes[i].name) == len &&
		    strncmp(classes[i].name, name, len) == 0)
			return classes[i].fn(c);
	return false;
}

static bool valid_class(const char *name, size_t len)
{
	static const char *const names[] = { "alnum", "alpha", "blank",
	    "cntrl", "digit", "graph", "lower", "print", "punct", "space",
	    "upper", "xdigit", NULL };

	for (int i = 0; names[i]; i++)
		if (strlen(names[i]) == len && strncmp(names[i], name, len) == 0)
			return true;
	return false;
}

/* p->s points just past '['. */
static struct node *parse_bracket(struct parser *p)
{
	struct node *n = new_node(p, N_SET);
	bool negate = false;
	bool first = true;

	if (!n || !(n->set = palloc(p, 256)))
		return NULL;
	if (*p->s == '^') {
		negate = true;
		p->s++;
	}
	for (;; first = false) {
		unsigned char c = *p->s;
		if (!c) {
			p->error = REG_EBRACK;
			return NULL;
		}
		if (c == ']' && !first) {
			p->s++;
			break;
		}
		if (c == '[' && p->s[1] == ':') {
			const char *name = p->s + 2;
			const char *end = strstr(name, ":]");
			if (!end || !valid_class(name, end - name)) {
				p->error = REG_ECTYPE;
				return NULL;
			}
			for (int ch = 0; ch < 256; ch++)
				if (class_member(name, end - name, ch))
					n->set[ch] = 1;
			p->s = end + 2;
			continue;
		}
		if (c == '[' && (p->s[1] == '.' || p->s[1] == '=')) {
			/* [.x.] and [=x=]: single characters only. */
			char close = p->s[1];
			if (!p->s[2] || p->s[3] != close || p->s[4] != ']') {
				p->error = REG_ECOLLATE;
				return NULL;
			}
			c = p->s[2];
			p->s += 5;
		} else {
			p->s++;
		}
		unsigned char hi = c;
		if (p->s[0] == '-' && p->s[1] && p->s[1] != ']') {
			hi = p->s[1];
			p->s += 2;
			if (hi < c) {
				p->error = REG_ERANGE;
				return NULL;
			}
		}
		for (int ch = c; ch <= hi; ch++) {
			n->set[ch] = 1;
			if (p->icase && isalpha(ch)) {
				n->set[tolower(ch)] = 1;
				n->set[toupper(ch)] = 1;
			}
		}
	}
	if (negate) {
		for (int ch = 0; ch < 256; ch++)
			n->set[ch] = !n->set[ch];
		if (p->prog->cflags & REG_NEWLINE)
			n->set['\n'] = 0;
	}
	n->set[0] = 0;
	return n;
}

static struct node *parse_alt(struct parser *p, int depth);

static bool at_close(struct parser *p)
{
	return p->ere ? *p->s == ')' : (p->s[0] == '\\' && p->s[1] == ')');
}

static bool at_bar(struct parser *p)
{
	return p->ere ? *p->s == '|' : (p->s[0] == '\\' && p->s[1] == '|');
}

/* Parse {m,n} (ERE) or \{m,n\} (BRE); p->s is past the opening brace. */
static bool parse_bounds(struct parser *p, int *min, int *max)
{
	char *end;

	if (!isdigit((unsigned char)*p->s)) {
		p->error = REG_BADBR;
		return false;
	}
	*min = strtol(p->s, &end, 10);
	p->s = end;
	*max = *min;
	if (*p->s == ',') {
		p->s++;
		if (isdigit((unsigned char)*p->s)) {
			*max = strtol(p->s, &end, 10);
			p->s = end;
		} else {
			*max = REP_INF;
		}
	}
	if (p->ere ? *p->s != '}' : (p->s[0] != '\\' || p->s[1] != '}')) {
		p->error = REG_EBRACE;
		return false;
	}
	p->s += p->ere ? 1 : 2;
	if (*max != REP_INF && *max < *min) {
		p->error = REG_BADBR;
		return false;
	}
	return true;
}

static struct node *parse_seq(struct parser *p, int depth)
{
	struct node *head = NULL, **tail = &head, *last = NULL;
	bool at_start = true;

	while (*p->s && !at_close(p) && !at_bar(p) && !p->error) {
		struct node *atom = NULL;
		unsigned char c = *p->s;

		/* Repetition operators apply to the previous atom. */
		int min = -2, max = 0;
		if (c == '*' && !(at_start && !p->ere)) {
			min = 0, max = REP_INF;
			p->s++;
		} else if (p->ere && (c == '+' || c == '?')) {
			min = c == '+';
			max = c == '+' ? REP_INF : 1;
			p->s++;
		} else if (!p->ere && c == '\\' &&
		    (p->s[1] == '+' || p->s[1] == '?')) {
			min = p->s[1] == '+';
			max = p->s[1] == '+' ? REP_INF : 1;
			p->s += 2;
		} else if (p->ere && c == '{' && isdigit((unsigned char)p->s[1])) {
			p->s++;
			if (!parse_bounds(p, &min, &max))
				return NULL;
		} else if (!p->ere && c == '\\' && p->s[1] == '{') {
			p->s += 2;
			if (!parse_bounds(p, &min, &max))
				return NULL;
		}
		if (min != -2) {
			/* (A leading BRE '*' never gets here: it is literal.) */
			if (!last || last->type == N_BOL || last->type == N_EOL) {
				p->error = REG_BADRPT;
				return NULL;
			}
			struct node *r = new_node(p, N_REP);
			if (!r)
				return NULL;
			*r = *last;
			last->type = N_REP;
			last->rep.child = r;
			r->next = NULL;
			last->rep.min = min;
			last->rep.max = max;
			continue;
		}

		at_start = false;
		if (c == '.') {
			atom = new_node(p, N_ANY);
			p->s++;
		} else if (c == '[') {
			p->s++;
			atom = parse_bracket(p);
		} else if (c == '^' && (p->ere || last == NULL)) {
			atom = new_node(p, N_BOL);
			p->s++;
			at_start = !p->ere;
		} else if (c == '$' && (p->ere || p->s[1] == '\0' ||
		    (p->s[1] == '\\' && (p->s[2] == ')' || p->s[2] == '|')))) {
			atom = new_node(p, N_EOL);
			p->s++;
		} else if ((p->ere && c == '(') ||
		    (!p->ere && c == '\\' && p->s[1] == '(')) {
			p->s += p->ere ? 1 : 2;
			int index = ++p->prog->ngroups;
			if (index >= MAX_GROUPS) {
				p->error = REG_ESPACE;
				return NULL;
			}
			atom = new_node(p, N_GROUP);
			if (!atom)
				return NULL;
			atom->group.index = index;
			atom->group.child = parse_alt(p, depth + 1);
			if (!at_close(p)) {
				p->error = REG_EPAREN;
				return NULL;
			}
			p->s += p->ere ? 1 : 2;
			at_start = false;
		} else if (c == '\\') {
			unsigned char e = p->s[1];
			if (!e) {
				p->error = REG_EESCAPE;
				return NULL;
			}
			p->s += 2;
			if (e >= '1' && e <= '9') {
				if (e - '0' > p->prog->ngroups) {
					p->error = REG_ESUBREG;
					return NULL;
				}
				atom = new_node(p, N_BACKREF);
				if (atom)
					atom->backref = e - '0';
			} else if (e == 'n') {
				atom = char_node(p, '\n');
			} else if (e == 't') {
				atom = char_node(p, '\t');
			} else {
				atom = char_node(p, e);
			}
		} else if (p->ere && c == ')' && depth == 0) {
			atom = char_node(p, c);
			p->s++;
		} else {
			atom = char_node(p, c);
			p->s++;
		}
		if (!atom)
			return NULL;
		*tail = atom;
		tail = &atom->next;
		last = atom;
	}
	return head;
}

static struct node *parse_alt(struct parser *p, int depth)
{
	struct node *first = parse_seq(p, depth);

	if (!at_bar(p) || p->error)
		return first;

	struct node *alt = new_node(p, N_ALT);
	int cap = 4;
	if (!alt || !(alt->alt.alts = palloc(p, cap * sizeof(struct node *))))
		return NULL;
	alt->alt.alts[alt->alt.n++] = first;
	while (at_bar(p) && !p->error) {
		p->s += p->ere ? 1 : 2;
		if (alt->alt.n == cap) {
			struct node **v = palloc(p, cap * 2 * sizeof(*v));
			if (!v)
				return NULL;
			memcpy(v, alt->alt.alts, cap * sizeof(*v));
			alt->alt.alts = v;
			cap *= 2;
		}
		alt->alt.alts[alt->alt.n++] = parse_seq(p, depth);
	}
	return alt;
}

static void free_prog(struct prog *g)
{
	for (size_t i = 0; i < g->nallocs; i++)
		free(g->allocs[i]);
	free(g->allocs);
	free(g);
}

int regcomp(regex_t *restrict re, const char *restrict pattern, int cflags)
{
	struct prog *g = calloc(1, sizeof(*g));
	struct parser p = {
		.s = pattern, .ere = cflags & REG_EXTENDED,
		.icase = cflags & REG_ICASE, .prog = g,
	};

	if (!g)
		return REG_ESPACE;
	g->cflags = cflags;
	g->root = parse_alt(&p, 0);
	if (!p.error && *p.s)
		p.error = REG_EPAREN;	/* a stray closing parenthesis */
	if (p.error) {
		free_prog(g);
		return p.error;
	}
	re->re_nsub = g->ngroups;
	re->__prog = g;
	re->__cflags = cflags;
	return 0;
}

void regfree(regex_t *re)
{
	if (re->__prog)
		free_prog(re->__prog);
	re->__prog = NULL;
}

/* ------------------------------------------------------------ matching */

struct ctx {
	const char	*start;
	const char	*end;
	int		cflags, eflags;
	regmatch_t	sub[MAX_GROUPS];
	unsigned	steps;
};

enum ktype { K_SEQ, K_GROUP_END, K_REP };

struct cont {
	enum ktype		type;
	const struct node	*n;
	int			count;
	const char		*iter_start;
	const struct cont	*next;
};

static const char *match(struct ctx *c, const struct node *n, const char *s,
    const struct cont *k);
static const char *repeat(struct ctx *c, const struct node *n, int count,
    const char *s, const struct cont *k);

static const char *resume(struct ctx *c, const struct cont *k, const char *s)
{
	if (!k)
		return s;
	switch (k->type) {
	case K_SEQ:
		return match(c, k->n, s, k->next);
	case K_GROUP_END: {
		regmatch_t *m = &c->sub[k->n->group.index];
		regoff_t old = m->rm_eo;
		m->rm_eo = s - c->start;
		const char *r = match(c, k->n->next, s, k->next);
		if (!r)
			m->rm_eo = old;
		return r;
	}
	case K_REP:
		/*
		 * An iteration that matched nothing would match nothing
		 * forever: count the minimum as met and move on.
		 */
		if (s == k->iter_start)
			return match(c, k->n->next, s, k->next);
		return repeat(c, k->n, k->count, s, k->next);
	}
	return NULL;
}

static bool at_bol(struct ctx *c, const char *s)
{
	if (s == c->start)
		return !(c->eflags & REG_NOTBOL);
	return (c->cflags & REG_NEWLINE) && s[-1] == '\n';
}

static bool at_eol(struct ctx *c, const char *s)
{
	if (s == c->end)
		return !(c->eflags & REG_NOTEOL);
	return (c->cflags & REG_NEWLINE) && *s == '\n';
}

static const char *repeat(struct ctx *c, const struct node *n, int count,
    const char *s, const struct cont *k)
{
	if (n->rep.max == REP_INF || count < n->rep.max) {
		struct cont more = { K_REP, n, count + 1, s, k };
		const char *r = match(c, n->rep.child, s, &more);
		if (r)
			return r;
	}
	if (count >= n->rep.min)
		return match(c, n->next, s, k);
	return NULL;
}

static const char *match(struct ctx *c, const struct node *n, const char *s,
    const struct cont *k)
{
	for (;;) {
		if (!n)
			return resume(c, k, s);
		if (++c->steps > 50000000)
			return NULL;	/* pathological pattern */

		switch (n->type) {
		case N_CHAR:
			if (s == c->end || (unsigned char)*s != n->c)
				return NULL;
			s++;
			break;
		case N_ANY:
			if (s == c->end ||
			    ((c->cflags & REG_NEWLINE) && *s == '\n'))
				return NULL;
			s++;
			break;
		case N_SET:
			if (s == c->end || !n->set[(unsigned char)*s])
				return NULL;
			s++;
			break;
		case N_BOL:
			if (!at_bol(c, s))
				return NULL;
			break;
		case N_EOL:
			if (!at_eol(c, s))
				return NULL;
			break;
		case N_BACKREF: {
			regmatch_t *m = &c->sub[n->backref];
			if (m->rm_so < 0 || m->rm_eo < 0)
				return NULL;
			size_t len = m->rm_eo - m->rm_so;
			if ((size_t)(c->end - s) < len ||
			    memcmp(s, c->start + m->rm_so, len) != 0)
				return NULL;
			s += len;
			break;
		}
		case N_GROUP: {
			regmatch_t *m = &c->sub[n->group.index];
			regmatch_t old = *m;
			struct cont end = { K_GROUP_END, n, 0, NULL, k };
			m->rm_so = s - c->start;
			const char *r = match(c, n->group.child, s, &end);
			if (!r)
				*m = old;
			return r;
		}
		case N_ALT: {
			struct cont after = { K_SEQ, n->next, 0, NULL, k };
			for (int i = 0; i < n->alt.n; i++) {
				const char *r = match(c, n->alt.alts[i], s, &after);
				if (r)
					return r;
			}
			return NULL;
		}
		case N_REP:
			return repeat(c, n, 0, s, k);
		}
		n = n->next;
	}
}

int regexec(const regex_t *restrict re, const char *restrict s,
    size_t nmatch, regmatch_t *restrict pmatch, int eflags)
{
	const struct prog *g = re->__prog;
	struct ctx c = {
		.start = s, .end = s + strlen(s),
		.cflags = g->cflags, .eflags = eflags,
	};

	if (g->cflags & REG_NOSUB)
		nmatch = 0;
	for (const char *p = s; p <= c.end; p++) {
		for (int i = 0; i < MAX_GROUPS; i++)
			c.sub[i].rm_so = c.sub[i].rm_eo = -1;
		const char *e = match(&c, g->root, p, NULL);
		if (!e)
			continue;
		c.sub[0].rm_so = p - s;
		c.sub[0].rm_eo = e - s;
		for (size_t i = 0; i < nmatch; i++) {
			if (i < MAX_GROUPS && (int)i <= g->ngroups)
				pmatch[i] = c.sub[i];
			else
				pmatch[i].rm_so = pmatch[i].rm_eo = -1;
		}
		return 0;
	}
	return REG_NOMATCH;
}

size_t regerror(int err, const regex_t *restrict re, char *restrict buf,
    size_t size)
{
	static const char *const msgs[] = {
		[0] = "Success",
		[REG_NOMATCH] = "No match",
		[REG_BADPAT] = "Invalid regular expression",
		[REG_ECOLLATE] = "Invalid collating element",
		[REG_ECTYPE] = "Invalid character class",
		[REG_EESCAPE] = "Trailing backslash",
		[REG_ESUBREG] = "Invalid back reference",
		[REG_EBRACK] = "Unmatched [",
		[REG_EPAREN] = "Unmatched ( or )",
		[REG_EBRACE] = "Unmatched {",
		[REG_BADBR] = "Invalid content of {}",
		[REG_ERANGE] = "Invalid range end",
		[REG_ESPACE] = "Out of memory",
		[REG_BADRPT] = "Invalid preceding regular expression",
	};
	const char *msg = err >= 0 && err <= REG_BADRPT && msgs[err] ?
	    msgs[err] : "Unknown error";
	size_t len = strlen(msg) + 1;
	(void)re;

	if (size) {
		size_t n = len < size ? len : size;
		memcpy(buf, msg, n - 1);
		buf[n - 1] = '\0';
	}
	return len;
}
