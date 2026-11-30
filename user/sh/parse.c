/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Tokeniser and recursive-descent parser for the shell grammar of
 * POSIX.1-2017 XCU 2.10.
 *
 * Words are kept exactly as written, quotes included; expand.c interprets
 * them at execution time.  The tokeniser only needs to know where a word
 * ends, which means tracking quotes and nested $(...), ${...}, $((...))
 * and `...`.
 *
 * All nodes are allocated from an arena owned by the parser and freed
 * with it, unless a function definition requires the tree to live on.
 */
#include <ctype.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh.h"

enum tok {
	T_EOF, T_NEWLINE, T_WORD, T_IO_NUMBER,
	T_SEMI, T_AMP, T_PIPE, T_AND_IF, T_OR_IF, T_DSEMI,
	T_LPAREN, T_RPAREN,
	T_LESS, T_GREAT, T_DLESS, T_DGREAT, T_LESSAND, T_GREATAND,
	T_LESSGREAT, T_DLESSDASH, T_CLOBBER,
};

struct token {
	enum tok	type;
	char		*text;		/* T_WORD, T_IO_NUMBER */
	size_t		start;
};

struct heredoc {
	struct heredoc	*next;
	struct redir	*redir;
	char		*delim;
	bool		strip_tabs;
};

struct chunk {
	struct chunk	*next;
	size_t		used, size;
	char		data[];
};

struct parser {
	const char	*src;
	size_t		pos;
	struct token	peeked[2];
	int		npeeked;
	struct heredoc	*heredocs;
	struct chunk	*arena;
	bool		keep;
	enum parse_status error;
	jmp_buf		fail;
};

/* ---------------------------------------------------------------- arena */

static void *alloc(struct parser *p, size_t n)
{
	n = (n + 7) & ~(size_t)7;
	if (!p->arena || p->arena->used + n > p->arena->size) {
		size_t size = n > 4000 ? n : 4000;
		struct chunk *c = xmalloc(sizeof(*c) + size);
		c->size = size;
		c->used = 0;
		c->next = p->arena;
		p->arena = c;
	}
	void *r = p->arena->data + p->arena->used;
	p->arena->used += n;
	memset(r, 0, n);
	return r;
}

static char *alloc_str(struct parser *p, const char *s, size_t len)
{
	char *r = alloc(p, len + 1);

	memcpy(r, s, len);
	r[len] = '\0';
	return r;
}

struct parser *parser_new(const char *src)
{
	struct parser *p = xmalloc(sizeof(*p));

	memset(p, 0, sizeof(*p));
	p->src = src;
	return p;
}

void parser_keep(struct parser *p)
{
	p->keep = true;
}

void parser_free(struct parser *p)
{
	if (!p->keep) {
		while (p->arena) {
			struct chunk *next = p->arena->next;
			free(p->arena);
			p->arena = next;
		}
	}
	free(p);
}

size_t parser_offset(struct parser *p)
{
	return p->npeeked ? p->peeked[0].start : p->pos;
}

/* --------------------------------------------------------------- errors */

static _Noreturn void incomplete(struct parser *p)
{
	p->error = PARSE_INCOMPLETE;
	longjmp(p->fail, 1);
}

static _Noreturn void syntax_error(struct parser *p, const char *fmt, ...)
{
	va_list ap;

	fprintf(stderr, "sh: syntax error: ");
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	p->error = PARSE_ERROR;
	longjmp(p->fail, 1);
}

/* ------------------------------------------------------------ tokeniser */

static char cur(struct parser *p)
{
	return p->src[p->pos];
}

static bool is_meta(char c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == ';' || c == '&' ||
	    c == '|' || c == '<' || c == '>' || c == '(' || c == ')' ||
	    c == '\0';
}

static void skip_quoted(struct parser *p, char close);
static void skip_dollar(struct parser *p);

/* Skip a `...` command substitution; p->pos is just past the opening `. */
static void skip_backquote(struct parser *p)
{
	for (;;) {
		char c = cur(p);
		if (c == '\0')
			incomplete(p);
		p->pos++;
		if (c == '\\' && cur(p))
			p->pos++;
		else if (c == '`')
			return;
	}
}

/*
 * Skip balanced text up to 'close', honouring quotes and nested
 * substitutions.  Used for $(...) (close = ')') and ${...} (close = '}').
 *
 * Inside $(...) a case statement's patterns end in an unbalanced ')',
 * so the words "case" and "esac" are tracked to know when a ')' is a
 * pattern terminator rather than the end of the substitution.
 */
static void skip_nested(struct parser *p, char close)
{
	int depth = 0, cases = 0;

	for (;;) {
		char c = cur(p);
		if (c == '\0')
			incomplete(p);

		if (close == ')' && (isalpha((unsigned char)c) || c == '_') &&
		    (p->pos == 0 ||
		    strchr(" \t\n;&|()", p->src[p->pos - 1]))) {
			size_t start = p->pos;
			while (isalnum((unsigned char)cur(p)) || cur(p) == '_')
				p->pos++;
			size_t len = p->pos - start;
			if (is_meta(cur(p))) {
				if (len == 4 && !strncmp(p->src + start, "case", 4))
					cases++;
				else if (len == 4 && cases &&
				    !strncmp(p->src + start, "esac", 4))
					cases--;
			}
			continue;
		}

		p->pos++;
		switch (c) {
		case '\\':
			if (cur(p))
				p->pos++;
			break;
		case '\'':
			if (close == ')') {
				while (cur(p) && cur(p) != '\'')
					p->pos++;
				if (!cur(p))
					incomplete(p);
				p->pos++;
			}
			break;
		case '"':
			skip_quoted(p, '"');
			break;
		case '`':
			skip_backquote(p);
			break;
		case '$':
			skip_dollar(p);
			break;
		case '#':
			/* A comment inside $( ) runs to the end of the line. */
			if (close == ')' && p->pos >= 2 &&
			    strchr(" \t\n(;&|", p->src[p->pos - 2])) {
				while (cur(p) && cur(p) != '\n')
					p->pos++;
			}
			break;
		case '(':
			if (close == ')')
				depth++;
			break;
		default:
			if (c == close) {
				if (depth > 0)
					depth--;
				else if (!cases)
					return;
			}
			break;
		}
	}
}

/* p->pos is just past a '$'. */
static void skip_dollar(struct parser *p)
{
	if (cur(p) == '(') {
		p->pos++;
		skip_nested(p, ')');
	} else if (cur(p) == '{') {
		p->pos++;
		skip_nested(p, '}');
	}
}

/* p->pos is just past an opening double quote. */
static void skip_quoted(struct parser *p, char close)
{
	for (;;) {
		char c = cur(p);
		if (c == '\0')
			incomplete(p);
		p->pos++;
		if (c == close)
			return;
		if (c == '\\' && cur(p))
			p->pos++;
		else if (c == '$')
			skip_dollar(p);
		else if (c == '`')
			skip_backquote(p);
	}
}

static void read_heredocs(struct parser *p);

static struct token scan(struct parser *p)
{
	struct token t = { T_EOF, NULL, 0 };

	for (;;) {
		char c = cur(p);
		if (c == ' ' || c == '\t') {
			p->pos++;
		} else if (c == '\\' && p->src[p->pos + 1] == '\n') {
			p->pos += 2;
		} else if (c == '#') {
			while (cur(p) && cur(p) != '\n')
				p->pos++;
		} else {
			break;
		}
	}

	t.start = p->pos;
	const char *s = p->src + p->pos;
	static const struct { const char *op; enum tok type; } ops[] = {
		{ "&&", T_AND_IF }, { "||", T_OR_IF }, { ";;", T_DSEMI },
		{ "<<-", T_DLESSDASH }, { "<<", T_DLESS }, { ">>", T_DGREAT },
		{ "<&", T_LESSAND }, { ">&", T_GREATAND }, { "<>", T_LESSGREAT },
		{ ">|", T_CLOBBER }, { ";", T_SEMI }, { "&", T_AMP },
		{ "|", T_PIPE }, { "(", T_LPAREN }, { ")", T_RPAREN },
		{ "<", T_LESS }, { ">", T_GREAT },
	};

	if (*s == '\0')
		return t;
	if (*s == '\n') {
		p->pos++;
		t.type = T_NEWLINE;
		read_heredocs(p);
		return t;
	}
	for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
		size_t n = strlen(ops[i].op);
		if (strncmp(s, ops[i].op, n) == 0) {
			p->pos += n;
			t.type = ops[i].type;
			return t;
		}
	}

	/* A word. */
	size_t start = p->pos;
	while (!is_meta(cur(p))) {
		char c = cur(p);
		p->pos++;
		switch (c) {
		case '\\':
			if (cur(p))
				p->pos++;
			break;
		case '\'':
			while (cur(p) && cur(p) != '\'')
				p->pos++;
			if (!cur(p))
				incomplete(p);
			p->pos++;
			break;
		case '"':
			skip_quoted(p, '"');
			break;
		case '`':
			skip_backquote(p);
			break;
		case '$':
			skip_dollar(p);
			break;
		}
	}

	t.text = alloc_str(p, p->src + start, p->pos - start);
	t.type = T_WORD;

	/* All digits, directly followed by a redirection operator. */
	bool digits = true;
	for (const char *d = t.text; *d; d++)
		if (!isdigit((unsigned char)*d))
			digits = false;
	if (digits && (cur(p) == '<' || cur(p) == '>'))
		t.type = T_IO_NUMBER;
	return t;
}

static struct token *peek(struct parser *p)
{
	if (!p->npeeked)
		p->peeked[p->npeeked++] = scan(p);
	return &p->peeked[0];
}

static struct token *peek2(struct parser *p)
{
	peek(p);
	if (p->npeeked < 2)
		p->peeked[p->npeeked++] = scan(p);
	return &p->peeked[1];
}

static struct token next(struct parser *p)
{
	struct token t = *peek(p);

	p->peeked[0] = p->peeked[1];
	p->npeeked--;
	return t;
}

static bool accept(struct parser *p, enum tok type)
{
	if (peek(p)->type != type)
		return false;
	next(p);
	return true;
}

static void expect(struct parser *p, enum tok type, const char *what)
{
	if (accept(p, type))
		return;
	if (peek(p)->type == T_EOF)
		incomplete(p);
	syntax_error(p, "expected %s", what);
}

static bool is_word(struct parser *p, const char *w)
{
	struct token *t = peek(p);

	return t->type == T_WORD && strcmp(t->text, w) == 0;
}

static void expect_word(struct parser *p, const char *w)
{
	if (is_word(p, w)) {
		next(p);
		return;
	}
	if (peek(p)->type == T_EOF)
		incomplete(p);
	syntax_error(p, "expected '%s'", w);
}

static void linebreak(struct parser *p)
{
	while (accept(p, T_NEWLINE))
		;
}

/* ----------------------------------------------------------- here-docs */

/* Remove quotes from a here-doc delimiter, noting whether any were present. */
static char *unquote_delim(struct parser *p, const char *w, bool *quoted)
{
	char *out = alloc(p, strlen(w) + 1);
	size_t n = 0;

	*quoted = false;
	for (; *w; w++) {
		if (*w == '\\' && w[1]) {
			*quoted = true;
			out[n++] = *++w;
		} else if (*w == '\'' || *w == '"') {
			char q = *w;
			*quoted = true;
			for (w++; *w && *w != q; w++)
				out[n++] = *w;
			if (!*w)
				break;
		} else {
			out[n++] = *w;
		}
	}
	out[n] = '\0';
	return out;
}

static void read_heredocs(struct parser *p)
{
	while (p->heredocs) {
		struct heredoc *h = p->heredocs;
		size_t cap = 256, len = 0;
		char *body = xmalloc(cap);

		for (;;) {
			const char *line = p->src + p->pos;
			const char *nl = strchr(line, '\n');
			if (!*line) {
				free(body);
				incomplete(p);
			}
			size_t llen = nl ? (size_t)(nl - line) : strlen(line);
			p->pos += llen + (nl ? 1 : 0);
			if (h->strip_tabs)
				while (llen && *line == '\t')
					line++, llen--;
			if (llen == strlen(h->delim) &&
			    strncmp(line, h->delim, llen) == 0)
				break;
			while (len + llen + 2 > cap)
				body = xrealloc(body, cap *= 2);
			memcpy(body + len, line, llen);
			len += llen;
			body[len++] = '\n';
		}
		body[len] = '\0';
		h->redir->word = alloc_str(p, body, len);
		free(body);
		p->heredocs = h->next;
	}
}

/* -------------------------------------------------------------- grammar */

static struct node *new_node(struct parser *p, enum node_type type)
{
	struct node *n = alloc(p, sizeof(*n));

	n->type = type;
	return n;
}

/* A growable NULL-terminated array of pointers, in the arena. */
struct vec {
	void	**v;
	int	n, cap;
};

static void vec_push(struct parser *p, struct vec *v, void *x)
{
	if (v->n + 2 > v->cap) {
		int cap = v->cap ? v->cap * 2 : 8;
		void **nv = alloc(p, cap * sizeof(void *));
		if (v->n)
			memcpy(nv, v->v, v->n * sizeof(void *));
		v->v = nv;
		v->cap = cap;
	}
	v->v[v->n++] = x;
	v->v[v->n] = NULL;
}

static bool is_redir_op(enum tok t)
{
	return t >= T_LESS && t <= T_CLOBBER;
}

static struct redir *parse_redir(struct parser *p)
{
	struct redir *r = alloc(p, sizeof(*r));
	int fd = -1;
	struct token t;

	if (peek(p)->type == T_IO_NUMBER)
		fd = atoi(next(p).text);
	t = next(p);
	switch (t.type) {
	case T_LESS:		r->type = R_IN; break;
	case T_GREAT:		r->type = R_OUT; break;
	case T_CLOBBER:		r->type = R_CLOBBER; break;
	case T_DGREAT:		r->type = R_APPEND; break;
	case T_LESSGREAT:	r->type = R_RDWR; break;
	case T_LESSAND:		r->type = R_DUPIN; break;
	case T_GREATAND:	r->type = R_DUPOUT; break;
	case T_DLESS:
	case T_DLESSDASH:	r->type = R_HEREDOC; break;
	default:
		syntax_error(p, "bad redirection");
	}
	if (fd < 0)
		fd = (r->type == R_IN || r->type == R_RDWR ||
		    r->type == R_DUPIN || r->type == R_HEREDOC) ? 0 : 1;
	r->fd = fd;

	if (peek(p)->type != T_WORD) {
		if (peek(p)->type == T_EOF)
			incomplete(p);
		syntax_error(p, "expected a word after redirection");
	}
	char *word = next(p).text;

	if (r->type == R_HEREDOC) {
		struct heredoc *h = alloc(p, sizeof(*h));
		h->redir = r;
		h->delim = unquote_delim(p, word, &r->quoted);
		h->strip_tabs = t.type == T_DLESSDASH;
		struct heredoc **pp = &p->heredocs;
		while (*pp)
			pp = &(*pp)->next;
		*pp = h;
	} else {
		r->word = word;
	}
	return r;
}

static struct redir *parse_redirs(struct parser *p)
{
	struct redir *head = NULL, **tail = &head;

	while (peek(p)->type == T_IO_NUMBER || is_redir_op(peek(p)->type)) {
		*tail = parse_redir(p);
		tail = &(*tail)->next;
	}
	return head;
}

static struct node *parse_and_or(struct parser *p);
static struct node *parse_cmd(struct parser *p);

static bool is_terminator(struct parser *p)
{
	static const char *const words[] = {
		"then", "else", "elif", "fi", "do", "done", "esac", "}", NULL,
	};
	struct token *t = peek(p);

	if (t->type == T_EOF || t->type == T_RPAREN || t->type == T_DSEMI)
		return true;
	if (t->type != T_WORD)
		return false;
	for (int i = 0; words[i]; i++)
		if (strcmp(t->text, words[i]) == 0)
			return true;
	return false;
}

/* compound_list: and_or items until a reserved terminator. */
static struct node *parse_compound_list(struct parser *p)
{
	struct node *n = new_node(p, N_LIST);
	struct vec items = { 0 }, async = { 0 };

	linebreak(p);
	while (!is_terminator(p)) {
		vec_push(p, &items, parse_and_or(p));
		bool bg = false;
		if (accept(p, T_AMP))
			bg = true;
		else if (!accept(p, T_SEMI) && peek(p)->type != T_NEWLINE)
			break;
		vec_push(p, &async, (void *)(long)bg);
		linebreak(p);
	}
	if (items.n == 0) {
		if (peek(p)->type == T_EOF)
			incomplete(p);
		syntax_error(p, "empty command list");
	}
	while (async.n < items.n)
		vec_push(p, &async, (void *)0L);

	n->list.items = (struct node **)items.v;
	n->list.n = items.n;
	n->list.async = alloc(p, items.n * sizeof(bool));
	for (int i = 0; i < items.n; i++)
		n->list.async[i] = async.v[i] != NULL;
	return n;
}

static struct node *parse_if(struct parser *p)
{
	struct node *n = new_node(p, N_IF);

	n->if_.cond = parse_compound_list(p);
	expect_word(p, "then");
	n->if_.then = parse_compound_list(p);
	if (is_word(p, "elif")) {
		next(p);
		n->if_.els = parse_if(p);
		return n;
	}
	if (is_word(p, "else")) {
		next(p);
		n->if_.els = parse_compound_list(p);
	}
	expect_word(p, "fi");
	return n;
}

static struct node *parse_do_group(struct parser *p)
{
	struct node *body;

	expect_word(p, "do");
	body = parse_compound_list(p);
	expect_word(p, "done");
	return body;
}

static struct node *parse_for(struct parser *p)
{
	struct node *n = new_node(p, N_FOR);
	struct token t = next(p);

	if (t.type != T_WORD || !valid_name(t.text, strlen(t.text)))
		syntax_error(p, "bad for loop variable");
	n->for_.var = t.text;
	linebreak(p);
	if (is_word(p, "in")) {
		struct vec words = { 0 };
		next(p);
		while (peek(p)->type == T_WORD)
			vec_push(p, &words, next(p).text);
		/* "in" with no words: an empty list, unlike no "in" at all. */
		n->for_.words = words.v ? (char **)words.v :
		    alloc(p, sizeof(char *));
		if (!accept(p, T_SEMI))
			expect(p, T_NEWLINE, "';' or newline");
		linebreak(p);
	} else {
		accept(p, T_SEMI);
		linebreak(p);
	}
	n->for_.body = parse_do_group(p);
	return n;
}

static struct node *parse_case(struct parser *p)
{
	struct node *n = new_node(p, N_CASE);
	struct case_item **tail = &n->case_.items;
	struct token t = next(p);

	if (t.type != T_WORD)
		syntax_error(p, "expected a word after 'case'");
	n->case_.word = t.text;
	linebreak(p);
	expect_word(p, "in");
	linebreak(p);

	while (!is_word(p, "esac")) {
		struct case_item *item = alloc(p, sizeof(*item));
		struct vec pats = { 0 };

		accept(p, T_LPAREN);
		do {
			if (peek(p)->type != T_WORD) {
				if (peek(p)->type == T_EOF)
					incomplete(p);
				syntax_error(p, "expected a case pattern");
			}
			vec_push(p, &pats, next(p).text);
		} while (accept(p, T_PIPE));
		expect(p, T_RPAREN, "')'");
		item->patterns = (char **)pats.v;

		linebreak(p);
		if (peek(p)->type != T_DSEMI && !is_word(p, "esac"))
			item->body = parse_compound_list(p);
		*tail = item;
		tail = &item->next;

		if (!accept(p, T_DSEMI))
			break;
		linebreak(p);
	}
	expect_word(p, "esac");
	return n;
}

static struct node *parse_compound(struct parser *p)
{
	struct node *n;
	struct token *t = peek(p);

	if (t->type == T_LPAREN) {
		next(p);
		n = new_node(p, N_SUBSHELL);
		n->body = parse_compound_list(p);
		expect(p, T_RPAREN, "')'");
	} else if (strcmp(t->text, "{") == 0) {
		next(p);
		n = new_node(p, N_BRACE);
		n->body = parse_compound_list(p);
		expect_word(p, "}");
	} else if (strcmp(t->text, "if") == 0) {
		next(p);
		n = parse_if(p);
	} else if (strcmp(t->text, "while") == 0 ||
	    strcmp(t->text, "until") == 0) {
		bool until = t->text[0] == 'u';
		next(p);
		n = new_node(p, until ? N_UNTIL : N_WHILE);
		n->loop.cond = parse_compound_list(p);
		n->loop.body = parse_do_group(p);
	} else if (strcmp(t->text, "for") == 0) {
		next(p);
		n = parse_for(p);
	} else if (strcmp(t->text, "case") == 0) {
		next(p);
		n = parse_case(p);
	} else {
		return NULL;
	}
	n->redirs = parse_redirs(p);
	return n;
}

static bool starts_compound(struct parser *p)
{
	static const char *const words[] = {
		"{", "if", "while", "until", "for", "case", NULL,
	};
	struct token *t = peek(p);

	if (t->type == T_LPAREN)
		return true;
	if (t->type != T_WORD)
		return false;
	for (int i = 0; words[i]; i++)
		if (strcmp(t->text, words[i]) == 0)
			return true;
	return false;
}

static struct node *parse_simple(struct parser *p)
{
	struct node *n = new_node(p, N_SIMPLE);
	struct vec assigns = { 0 }, words = { 0 };
	struct redir *redirs = NULL, **rtail = &redirs;

	for (;;) {
		struct token *t = peek(p);
		if (t->type == T_IO_NUMBER || is_redir_op(t->type)) {
			*rtail = parse_redir(p);
			rtail = &(*rtail)->next;
		} else if (t->type == T_WORD) {
			if (words.n == 0 && is_assignment(t->text))
				vec_push(p, &assigns, next(p).text);
			else
				vec_push(p, &words, next(p).text);
		} else {
			break;
		}
	}
	if (!assigns.n && !words.n && !redirs) {
		struct token *t = peek(p);
		if (t->type == T_EOF)
			incomplete(p);
		syntax_error(p, "unexpected '%.*s'", (int)strcspn(p->src +
		    t->start, "\n"), p->src + t->start);
	}
	n->simple.assigns = (char **)assigns.v;
	n->simple.words = (char **)words.v;
	n->redirs = redirs;
	return n;
}

static struct node *parse_cmd(struct parser *p)
{
	struct token *t = peek(p);

	if (t->type == T_WORD && peek2(p)->type == T_LPAREN &&
	    valid_name(t->text, strlen(t->text))) {
		struct node *n = new_node(p, N_FUNCDEF);
		n->func.name = next(p).text;
		next(p);
		expect(p, T_RPAREN, "')' in function definition");
		linebreak(p);
		if (!starts_compound(p)) {
			if (peek(p)->type == T_EOF)
				incomplete(p);
			syntax_error(p, "function body must be a compound command");
		}
		n->func.body = parse_compound(p);
		p->keep = true;
		return n;
	}
	if (starts_compound(p))
		return parse_compound(p);
	return parse_simple(p);
}

static char *source_text(struct parser *p, size_t start, size_t end)
{
	while (end > start && isspace((unsigned char)p->src[end - 1]))
		end--;
	return alloc_str(p, p->src + start, end - start);
}

static struct node *parse_pipeline(struct parser *p)
{
	struct vec cmds = { 0 };
	bool bang = false;

	if (is_word(p, "!")) {
		next(p);
		bang = true;
	}
	vec_push(p, &cmds, parse_cmd(p));
	while (accept(p, T_PIPE)) {
		linebreak(p);
		vec_push(p, &cmds, parse_cmd(p));
	}
	if (cmds.n == 1 && !bang)
		return cmds.v[0];

	struct node *n = new_node(p, N_PIPELINE);
	n->pipe.cmds = (struct node **)cmds.v;
	n->pipe.n = cmds.n;
	n->pipe.bang = bang;
	return n;
}

static struct node *parse_and_or(struct parser *p)
{
	size_t start = parser_offset(p);
	struct node *left = parse_pipeline(p);

	for (;;) {
		enum node_type type;
		if (accept(p, T_AND_IF))
			type = N_AND;
		else if (accept(p, T_OR_IF))
			type = N_OR;
		else
			break;
		linebreak(p);
		struct node *n = new_node(p, type);
		n->binary.left = left;
		n->binary.right = parse_pipeline(p);
		left = n;
	}
	left->text = source_text(p, start, parser_offset(p));
	return left;
}

/*
 * Parse one complete command: and-or lists separated by ';' or '&', up
 * to the end of the line.
 */
enum parse_status parse_command(struct parser *p, struct node **out)
{
	struct node *n;
	struct vec items = { 0 }, async = { 0 };
	size_t saved = p->pos;

	p->error = PARSE_OK;
	if (setjmp(p->fail)) {
		/* Leave the position where it was so the caller can retry. */
		if (p->error == PARSE_INCOMPLETE) {
			p->pos = saved;
			p->npeeked = 0;
			p->heredocs = NULL;
		}
		return p->error;
	}

	linebreak(p);
	if (peek(p)->type == T_EOF)
		return PARSE_EOF;

	for (;;) {
		vec_push(p, &items, parse_and_or(p));
		bool bg = accept(p, T_AMP);
		if (!bg)
			accept(p, T_SEMI);
		vec_push(p, &async, (void *)(long)bg);
		struct token *t = peek(p);
		if (t->type == T_NEWLINE || t->type == T_EOF)
			break;
		if (t->type == T_SEMI || t->type == T_AMP ||
		    t->type == T_RPAREN || t->type == T_DSEMI ||
		    is_terminator(p))
			syntax_error(p, "unexpected '%.*s'",
			    (int)strcspn(p->src + t->start, "\n"),
			    p->src + t->start);
	}
	/* Consume the newline now so that pending here-documents are read. */
	if (peek(p)->type == T_NEWLINE)
		next(p);
	if (p->heredocs)
		incomplete(p);

	n = new_node(p, N_LIST);
	n->list.items = (struct node **)items.v;
	n->list.n = items.n;
	n->list.async = alloc(p, items.n * sizeof(bool));
	for (int i = 0; i < items.n; i++)
		n->list.async[i] = async.v[i] != NULL;
	*out = n;
	return PARSE_OK;
}

/*
 * For expand.c: given s just past "$(", "${" or "`", return the length up
 * to and including the matching close character, or 0 if unterminated.
 */
size_t subst_length(const char *s, char close)
{
	struct parser p = { .src = s };

	if (setjmp(p.fail))
		return 0;
	if (close == '`')
		skip_backquote(&p);
	else
		skip_nested(&p, close);
	return p.pos;
}
