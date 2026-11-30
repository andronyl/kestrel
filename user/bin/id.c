/* SPDX-License-Identifier: BSD-2-Clause */
/* id - return user identity */
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void print_user(const char *label, uid_t uid)
{
	struct passwd *pw = getpwuid(uid);

	printf("%s=%u", label, (unsigned)uid);
	if (pw)
		printf("(%s)", pw->pw_name);
}

static void print_group(const char *label, gid_t gid)
{
	struct group *gr = getgrgid(gid);

	printf("%s=%u", label, (unsigned)gid);
	if (gr)
		printf("(%s)", gr->gr_name);
}

int main(int argc, char **argv)
{
	uid_t uid = getuid(), euid = geteuid();
	gid_t gid = getgid(), egid = getegid();

	if (argc > 1 && strcmp(argv[1], "-u") == 0) {
		printf("%u\n", (unsigned)euid);
		return 0;
	}
	if (argc > 1 && strcmp(argv[1], "-g") == 0) {
		printf("%u\n", (unsigned)egid);
		return 0;
	}
	if (argc > 1 && strcmp(argv[1], "-un") == 0) {
		struct passwd *pw = getpwuid(euid);
		printf("%s\n", pw ? pw->pw_name : "?");
		return 0;
	}
	print_user("uid", uid);
	putchar(' ');
	print_group("gid", gid);
	if (euid != uid) {
		putchar(' ');
		print_user("euid", euid);
	}
	if (egid != gid) {
		putchar(' ');
		print_group("egid", egid);
	}
	putchar('\n');
	return 0;
}
