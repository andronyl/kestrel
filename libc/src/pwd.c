/* SPDX-License-Identifier: BSD-2-Clause */
/* User and group databases, read from /etc/passwd and /etc/group. */
#include <errno.h>
#include <grp.h>
#include <stdbool.h>
#include <stdint.h>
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

/*
 * Reentrant lookups: the caller's buffer holds the line and, for groups,
 * the member list.  Not finding an entry is not an error.
 */
static int scan(const char *file, int nfields, bool (*match)(char **,
    const void *), const void *key, char *buf, size_t size, char **f)
{
	FILE *fp = fopen(file, "re");
	int err = 0, found = 0;

	if (!fp)
		return errno == ENOENT ? 0 : errno;
	while (!found) {
		if (!fgets(buf, size, fp))
			break;
		if (!strchr(buf, '\n') && !feof(fp)) {
			err = ERANGE;	/* the caller's buffer is too small */
			break;
		}
		if (split(buf, f, nfields) == nfields && match(f, key))
			found = 1;
	}
	fclose(fp);
	return err ? -err : found;
}

static bool match_name(char **f, const void *key)
{
	return strcmp(f[0], key) == 0;
}

static bool match_id(char **f, const void *key)
{
	return strtoul(f[2], NULL, 10) == *(const unsigned *)key;
}

static int pw_r(bool (*match)(char **, const void *), const void *key,
    struct passwd *pw_out, char *buf, size_t size, struct passwd **result)
{
	char *f[7];
	int r = scan("/etc/passwd", 7, match, key, buf, size, f);

	*result = NULL;
	if (r < 0)
		return -r;
	if (r == 0)
		return 0;
	pw_out->pw_name = f[0];
	pw_out->pw_passwd = f[1];
	pw_out->pw_uid = strtoul(f[2], NULL, 10);
	pw_out->pw_gid = strtoul(f[3], NULL, 10);
	pw_out->pw_gecos = f[4];
	pw_out->pw_dir = f[5];
	pw_out->pw_shell = f[6];
	*result = pw_out;
	return 0;
}

int getpwnam_r(const char *name, struct passwd *pw_out, char *buf,
    size_t size, struct passwd **result)
{
	return pw_r(match_name, name, pw_out, buf, size, result);
}

int getpwuid_r(uid_t uid, struct passwd *pw_out, char *buf, size_t size,
    struct passwd **result)
{
	unsigned id = uid;

	return pw_r(match_id, &id, pw_out, buf, size, result);
}

static int gr_r(bool (*match)(char **, const void *), const void *key,
    struct group *gr, char *buf, size_t size, struct group **result)
{
	char *f[4];
	int r = scan("/etc/group", 4, match, key, buf, size, f);

	*result = NULL;
	if (r < 0)
		return -r;
	if (r == 0)
		return 0;
	gr->gr_name = f[0];
	gr->gr_passwd = f[1];
	gr->gr_gid = strtoul(f[2], NULL, 10);

	/* The member list goes in the buffer after the line, aligned. */
	char *end = f[3] + strlen(f[3]) + 1;
	uintptr_t p = ((uintptr_t)end + sizeof(char *) - 1) &
	    ~(uintptr_t)(sizeof(char *) - 1);
	char **mem = (char **)p;
	size_t room = (buf + size > (char *)p) ?
	    (size_t)(buf + size - (char *)p) / sizeof(char *) : 0;
	size_t n = 0;
	char *save, *m = strtok_r(f[3], ",", &save);
	for (; m; m = strtok_r(NULL, ",", &save)) {
		if (n + 1 >= room)
			return ERANGE;
		mem[n++] = m;
	}
	if (room == 0)
		return ERANGE;
	mem[n] = NULL;
	gr->gr_mem = mem;
	*result = gr;
	return 0;
}

int getgrnam_r(const char *name, struct group *gr, char *buf, size_t size,
    struct group **result)
{
	return gr_r(match_name, name, gr, buf, size, result);
}

int getgrgid_r(gid_t gid, struct group *gr, char *buf, size_t size,
    struct group **result)
{
	unsigned id = gid;

	return gr_r(match_id, &id, gr, buf, size, result);
}

int getlogin_r(char *name, size_t size)
{
	char *n = getlogin();

	if (!n)
		return ENXIO;
	if (strlen(n) >= size)
		return ERANGE;
	strcpy(name, n);
	return 0;
}

/* Group database iteration. */
static FILE *grfile;

void setgrent(void)
{
	if (grfile)
		rewind(grfile);
}

void endgrent(void)
{
	if (grfile)
		fclose(grfile);
	grfile = NULL;
}

struct group *getgrent(void)
{
	static char line[LINE];
	static char *members[MAXMEM + 1];
	static struct group gr;
	char *f[4];

	if (!grfile && !(grfile = fopen("/etc/group", "re")))
		return NULL;
	while (fgets(line, sizeof(line), grfile)) {
		if (split(line, f, 4) != 4)
			continue;
		gr.gr_name = f[0];
		gr.gr_passwd = f[1];
		gr.gr_gid = strtoul(f[2], NULL, 10);
		int n = 0;
		char *save, *m = strtok_r(f[3], ",", &save);
		for (; m && n < MAXMEM; m = strtok_r(NULL, ",", &save))
			members[n++] = m;
		members[n] = NULL;
		gr.gr_mem = members;
		return &gr;
	}
	return NULL;
}

/* Supplementary groups: those whose member list names the user. */
int getgrouplist(const char *user, gid_t group, gid_t *groups, int *ngroups)
{
	struct group *g;
	int n = 0, max = *ngroups;

	if (max > 0)
		groups[0] = group;
	n = 1;
	setgrent();
	while ((g = getgrent())) {
		if (g->gr_gid == group)
			continue;
		for (char **m = g->gr_mem; *m; m++) {
			if (strcmp(*m, user) == 0) {
				if (n < max)
					groups[n] = g->gr_gid;
				n++;
				break;
			}
		}
	}
	endgrent();
	*ngroups = n;
	return n > max ? -1 : n;
}
