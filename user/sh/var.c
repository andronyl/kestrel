/* SPDX-License-Identifier: BSD-2-Clause */
/* Shell variables, positional parameters and options. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "sh.h"

struct var {
	struct var	*next;
	char		*name;
	char		*value;		/* NULL: declared (e.g. exported) but unset */
	int		flags;
};

static struct var *vars;

struct params params;
char *arg0 = "sh";

bool opt_errexit, opt_xtrace, opt_noglob, opt_nounset, opt_noclobber;
bool opt_interactive, opt_verbose, opt_allexport, opt_notify;

const char *option_string(void)
{
	static char buf[16];
	char *p = buf;

	if (opt_allexport) *p++ = 'a';
	if (opt_notify) *p++ = 'b';
	if (opt_noclobber) *p++ = 'C';
	if (opt_errexit) *p++ = 'e';
	if (opt_noglob) *p++ = 'f';
	if (opt_interactive) *p++ = 'i';
	if (job_control) *p++ = 'm';
	if (opt_nounset) *p++ = 'u';
	if (opt_verbose) *p++ = 'v';
	if (opt_xtrace) *p++ = 'x';
	*p = '\0';
	return buf;
}

bool valid_name(const char *s, size_t len)
{
	if (len == 0 || (!isalpha((unsigned char)s[0]) && s[0] != '_'))
		return false;
	for (size_t i = 1; i < len; i++)
		if (!isalnum((unsigned char)s[i]) && s[i] != '_')
			return false;
	return true;
}

bool is_assignment(const char *word)
{
	const char *eq = strchr(word, '=');

	return eq && eq != word && valid_name(word, eq - word);
}

static struct var *find(const char *name)
{
	for (struct var *v = vars; v; v = v->next)
		if (strcmp(v->name, name) == 0)
			return v;
	return NULL;
}

static struct var *create(const char *name)
{
	struct var *v = xmalloc(sizeof(*v));

	v->name = xstrdup(name);
	v->value = NULL;
	v->flags = 0;
	v->next = vars;
	vars = v;
	return v;
}

const char *var_get(const char *name)
{
	struct var *v = find(name);

	return v ? v->value : NULL;
}

bool var_set(const char *name, const char *value, int flags)
{
	struct var *v = find(name);

	if (v && (v->flags & V_READONLY)) {
		sh_error("%s: is read only", name);
		return false;
	}
	if (!v)
		v = create(name);
	char *copy = value ? xstrdup(value) : NULL;
	free(v->value);
	v->value = copy;
	v->flags |= flags;
	if (opt_allexport)
		v->flags |= V_EXPORT;
	return true;
}

void var_set_flags(const char *name, int flags)
{
	struct var *v = find(name);

	if (!v)
		v = create(name);
	v->flags |= flags;
}

bool var_unset(const char *name)
{
	for (struct var **pp = &vars; *pp; pp = &(*pp)->next) {
		struct var *v = *pp;
		if (strcmp(v->name, name) != 0)
			continue;
		if (v->flags & V_READONLY) {
			sh_error("%s: is read only", name);
			return false;
		}
		*pp = v->next;
		free(v->name);
		free(v->value);
		free(v);
		return true;
	}
	return true;
}

bool do_assignment(const char *word, int flags)
{
	const char *eq = strchr(word, '=');
	char name[256];
	size_t len = eq - word;

	if (len >= sizeof(name)) {
		sh_error("variable name too long");
		return false;
	}
	memcpy(name, word, len);
	name[len] = '\0';
	char *value = expand_word(eq + 1, EXP_TILDE);
	bool ok = !expand_failed && var_set(name, value, flags);
	free(value);
	if (opt_xtrace)
		fprintf(stderr, "%s%s\n", var_get("PS4") ? var_get("PS4") : "+ ",
		    word);
	return ok;
}

char **var_environ(void)
{
	size_t n = 0, i = 0;
	char **env;

	for (struct var *v = vars; v; v = v->next)
		if ((v->flags & V_EXPORT) && v->value)
			n++;
	env = xmalloc((n + 1) * sizeof(char *));
	for (struct var *v = vars; v; v = v->next) {
		if (!(v->flags & V_EXPORT) || !v->value)
			continue;
		size_t len = strlen(v->name) + strlen(v->value) + 2;
		env[i] = xmalloc(len);
		snprintf(env[i], len, "%s=%s", v->name, v->value);
		i++;
	}
	env[i] = NULL;
	return env;
}

static int cmp_var(const void *a, const void *b)
{
	return strcmp((*(struct var *const *)a)->name,
	    (*(struct var *const *)b)->name);
}

/* Print a value so that it can be read back in by the shell. */
static void print_quoted(const char *s)
{
	putchar('\'');
	for (; *s; s++) {
		if (*s == '\'')
			fputs("'\\''", stdout);
		else
			putchar(*s);
	}
	putchar('\'');
}

void var_print(int flag_filter, const char *prefix)
{
	size_t n = 0, i = 0;
	struct var **list;

	for (struct var *v = vars; v; v = v->next)
		n++;
	list = xmalloc((n + 1) * sizeof(*list));
	for (struct var *v = vars; v; v = v->next)
		list[i++] = v;
	qsort(list, n, sizeof(*list), cmp_var);

	for (i = 0; i < n; i++) {
		struct var *v = list[i];
		if (flag_filter && !(v->flags & flag_filter))
			continue;
		if (!flag_filter && !v->value)
			continue;
		if (prefix)
			printf("%s ", prefix);
		fputs(v->name, stdout);
		if (v->value) {
			putchar('=');
			print_quoted(v->value);
		}
		putchar('\n');
	}
	free(list);
}

void vars_init(char **envp)
{
	char buf[32];
	char cwd[4096];

	for (char **e = envp; e && *e; e++) {
		const char *eq = strchr(*e, '=');
		if (!eq || !valid_name(*e, eq - *e))
			continue;
		char *name = xmalloc(eq - *e + 1);
		memcpy(name, *e, eq - *e);
		name[eq - *e] = '\0';
		var_set(name, eq + 1, V_EXPORT);
		free(name);
	}

	var_set("IFS", " \t\n", 0);
	if (!var_get("PS1"))
		var_set("PS1", geteuid() == 0 ? "# " : "$ ", 0);
	var_set("PS2", "> ", 0);
	var_set("PS4", "+ ", 0);
	if (!var_get("PATH"))
		var_set("PATH", "/bin:/sbin", V_EXPORT);
	snprintf(buf, sizeof(buf), "%d", (int)getppid());
	var_set("PPID", buf, 0);
	if (getcwd(cwd, sizeof(cwd)))
		var_set("PWD", cwd, V_EXPORT);
	var_set("OPTIND", "1", 0);
}

void params_set(char **argv, int argc)
{
	char **v = xmalloc((argc + 1) * sizeof(char *));

	for (int i = 0; i < argc; i++)
		v[i] = xstrdup(argv[i]);
	v[argc] = NULL;
	free_strv(params.argv);
	params.argv = v;
	params.argc = argc;
}

/* Hand over the current parameters; the caller installs new ones. */
struct params params_save(void)
{
	struct params saved = params;

	params.argv = NULL;
	params.argc = 0;
	return saved;
}

void params_restore(struct params saved)
{
	free_strv(params.argv);
	params = saved;
}
