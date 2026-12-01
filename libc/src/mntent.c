/* SPDX-License-Identifier: BSD-2-Clause */
/* Mount table files: lines of "fsname dir type options freq passno". */
#include <mntent.h>
#include <stdlib.h>
#include <string.h>

FILE *setmntent(const char *file, const char *mode)
{
	return fopen(file, mode);
}

int endmntent(FILE *f)
{
	if (f)
		fclose(f);
	return 1;
}

static char *field(char **p)
{
	char *s = *p, *start;

	s += strspn(s, " \t");
	start = s;
	s += strcspn(s, " \t\n");
	if (*s)
		*s++ = '\0';
	*p = s;
	return start;
}

struct mntent *getmntent_r(FILE *f, struct mntent *ent, char *buf, int size)
{
	while (fgets(buf, size, f)) {
		char *p = buf + strspn(buf, " \t");
		if (*p == '#' || *p == '\n' || !*p)
			continue;
		ent->mnt_fsname = field(&p);
		ent->mnt_dir = field(&p);
		ent->mnt_type = field(&p);
		ent->mnt_opts = field(&p);
		ent->mnt_freq = atoi(field(&p));
		ent->mnt_passno = atoi(field(&p));
		if (!*ent->mnt_opts)
			ent->mnt_opts = MNTOPT_DEFAULTS;
		return ent;
	}
	return NULL;
}

struct mntent *getmntent(FILE *f)
{
	static struct mntent ent;
	static char buf[1024];

	return getmntent_r(f, &ent, buf, sizeof(buf));
}

int addmntent(FILE *f, const struct mntent *e)
{
	fseek(f, 0, SEEK_END);
	return fprintf(f, "%s %s %s %s %d %d\n", e->mnt_fsname, e->mnt_dir,
	    e->mnt_type, e->mnt_opts, e->mnt_freq, e->mnt_passno) < 0;
}

/* The option, if present as a whole comma-separated word. */
char *hasmntopt(const struct mntent *ent, const char *opt)
{
	size_t len = strlen(opt);
	char *p = ent->mnt_opts;

	while (p && *p) {
		if (!strncmp(p, opt, len) && (p[len] == ',' || p[len] == '=' ||
		    !p[len]))
			return p;
		p = strchr(p, ',');
		if (p)
			p++;
	}
	return NULL;
}
