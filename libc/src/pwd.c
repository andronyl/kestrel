/* SPDX-License-Identifier: BSD-2-Clause */
/* User and group databases, read from /etc/passwd and /etc/group. */
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LINE	512
#define MAXMEM	32

static FILE *pwfile;
static char pwline[LINE];
static struct passwd pw;

/* Split s at ':' into at most n fields; returns the count. */
static int split(char *s, char **fields, int n)
{
	int i = 0;

	s[strcspn(s, "\n")] = '\0';
	while (i < n) {
		fields[i++] = s;
		s = strchr(s, ':');
		if (!s)
			break;
		*s++ = '\0';
	}
	return i;
}

void setpwent(void)
{
	if (pwfile)
		rewind(pwfile);
}

void endpwent(void)
{
	if (pwfile)
		fclose(pwfile);
	pwfile = NULL;
}

struct passwd *getpwent(void)
{
	char *f[7];

	if (!pwfile && !(pwfile = fopen("/etc/passwd", "re")))
		return NULL;
	while (fgets(pwline, sizeof(pwline), pwfile)) {
		if (split(pwline, f, 7) != 7)
			continue;
		pw.pw_name = f[0];
		pw.pw_passwd = f[1];
		pw.pw_uid = strtoul(f[2], NULL, 10);
		pw.pw_gid = strtoul(f[3], NULL, 10);
		pw.pw_gecos = f[4];
		pw.pw_dir = f[5];
		pw.pw_shell = f[6];
		return &pw;
	}
	return NULL;
}

struct passwd *getpwnam(const char *name)
{
	struct passwd *p;

	setpwent();
	while ((p = getpwent()) && strcmp(p->pw_name, name) != 0)
		;
	endpwent();
	return p;
}

struct passwd *getpwuid(uid_t uid)
{
	struct passwd *p;

	setpwent();
	while ((p = getpwent()) && p->pw_uid != uid)
		;
	endpwent();
	return p;
}

static struct group *find_group(const char *name, gid_t gid)
{
	static char line[LINE];
	static char *members[MAXMEM + 1];
	static struct group gr;
	FILE *f = fopen("/etc/group", "re");
	char *fld[4];

	if (!f)
		return NULL;
	while (fgets(line, sizeof(line), f)) {
		if (split(line, fld, 4) != 4)
			continue;
		gr.gr_name = fld[0];
		gr.gr_passwd = fld[1];
		gr.gr_gid = strtoul(fld[2], NULL, 10);
		if (name ? strcmp(gr.gr_name, name) != 0 : gr.gr_gid != gid)
			continue;

		int n = 0;
		char *save, *m = strtok_r(fld[3], ",", &save);
		for (; m && n < MAXMEM; m = strtok_r(NULL, ",", &save))
			members[n++] = m;
		members[n] = NULL;
		gr.gr_mem = members;
		fclose(f);
		return &gr;
	}
	fclose(f);
	return NULL;
}

struct group *getgrnam(const char *name) { return find_group(name, 0); }
struct group *getgrgid(gid_t gid) { return find_group(NULL, gid); }

char *getlogin(void)
{
	struct passwd *p = getpwuid(getuid());

	return p ? p->pw_name : NULL;
}
