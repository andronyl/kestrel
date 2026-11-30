/* SPDX-License-Identifier: BSD-2-Clause */
/* ps - report process status, from /proc */
#include <dirent.h>
#include <err.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct pinfo {
	int		pid, ppid, pgid, sid;
	char		name[32];
	char		state;
	char		tty[16];
	unsigned	uid, utime, stime, pages;
};

static bool read_stat(int pid, struct pinfo *pi)
{
	char path[32], line[256];
	FILE *f;

	snprintf(path, sizeof(path), "/proc/%d/stat", pid);
	if (!(f = fopen(path, "r")))
		return false;
	bool ok = fgets(line, sizeof(line), f) != NULL;
	fclose(f);
	if (!ok)
		return false;

	/* The name is in parentheses and may contain spaces. */
	char *open = strchr(line, '('), *close = strrchr(line, ')');
	if (!open || !close)
		return false;
	size_t n = close - open - 1;
	if (n >= sizeof(pi->name))
		n = sizeof(pi->name) - 1;
	memcpy(pi->name, open + 1, n);
	pi->name[n] = '\0';
	pi->pid = pid;
	return sscanf(close + 1, " %c %d %d %d %15s %u %u %u %u", &pi->state,
	    &pi->ppid, &pi->pgid, &pi->sid, pi->tty, &pi->uid, &pi->utime,
	    &pi->stime, &pi->pages) == 9;
}

static int by_pid(const void *a, const void *b)
{
	return ((const struct pinfo *)a)->pid - ((const struct pinfo *)b)->pid;
}

int main(int argc, char **argv)
{
	bool all = false, full = false, lng = false;
	struct pinfo self, *list = NULL;
	size_t n = 0, cap = 0;
	int c;

	while ((c = getopt(argc, argv, "Aaefl")) != -1) {
		switch (c) {
		case 'A':
		case 'a':
		case 'e': all = true; break;
		case 'f': full = true; break;
		case 'l': lng = true; break;
		default:
			fprintf(stderr, "usage: ps [-Aaefl]\n");
			return 2;
		}
	}
	if (!read_stat(getpid(), &self))
		errx(1, "cannot read /proc (is it mounted?)");

	DIR *d = opendir("/proc");
	struct dirent *e;
	if (!d)
		err(1, "/proc");
	while ((e = readdir(d))) {
		char *end;
		long pid = strtol(e->d_name, &end, 10);
		if (*end || pid <= 0)
			continue;
		if (n == cap && !(list = realloc(list, (cap = cap ? cap * 2 : 32) *
		    sizeof(*list))))
			err(1, NULL);
		if (!read_stat(pid, &list[n]))
			continue;
		/* By default: processes on our terminal, as POSIX says. */
		if (!all && strcmp(list[n].tty, self.tty) != 0)
			continue;
		n++;
	}
	closedir(d);
	qsort(list, n, sizeof(*list), by_pid);

	if (full)
		printf("%-8s %5s %5s %-8s %8s %s\n", "UID", "PID", "PPID", "TTY",
		    "TIME", "CMD");
	else if (lng)
		printf("S %5s %5s %5s %5s %5s %-8s %8s %s\n", "UID", "PID", "PPID",
		    "PGID", "SZ", "TTY", "TIME", "CMD");
	else
		printf("%5s %-8s %8s %s\n", "PID", "TTY", "TIME", "CMD");

	for (size_t i = 0; i < n; i++) {
		struct pinfo *p = &list[i];
		unsigned secs = (p->utime + p->stime) / sysconf(_SC_CLK_TCK);
		char time[16];
		snprintf(time, sizeof(time), "%02u:%02u:%02u", secs / 3600,
		    secs / 60 % 60, secs % 60);
		if (full) {
			struct passwd *pw = getpwuid(p->uid);
			char uid[16];
			snprintf(uid, sizeof(uid), "%u", p->uid);
			printf("%-8s %5d %5d %-8s %8s %s\n", pw ? pw->pw_name : uid,
			    p->pid, p->ppid, p->tty, time, p->name);
		} else if (lng) {
			printf("%c %5u %5d %5d %5d %5u %-8s %8s %s\n", p->state,
			    p->uid, p->pid, p->ppid, p->pgid, p->pages * 4,
			    p->tty, time, p->name);
		} else {
			printf("%5d %-8s %8s %s\n", p->pid, p->tty, time, p->name);
		}
	}
	return 0;
}
