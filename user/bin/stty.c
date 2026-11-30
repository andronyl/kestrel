/* SPDX-License-Identifier: BSD-2-Clause */
/* stty - set the options for a terminal */
#include <err.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

enum field { IFLAG, OFLAG, CFLAG, LFLAG };

static const struct flag {
	const char	*name;
	enum field	field;
	tcflag_t	bit;
} flags[] = {
	{ "ignbrk", IFLAG, IGNBRK }, { "brkint", IFLAG, BRKINT },
	{ "ignpar", IFLAG, IGNPAR }, { "parmrk", IFLAG, PARMRK },
	{ "inpck", IFLAG, INPCK }, { "istrip", IFLAG, ISTRIP },
	{ "inlcr", IFLAG, INLCR }, { "igncr", IFLAG, IGNCR },
	{ "icrnl", IFLAG, ICRNL }, { "ixon", IFLAG, IXON },
	{ "ixany", IFLAG, IXANY }, { "ixoff", IFLAG, IXOFF },
	{ "opost", OFLAG, OPOST }, { "onlcr", OFLAG, ONLCR },
	{ "ocrnl", OFLAG, OCRNL }, { "onocr", OFLAG, ONOCR },
	{ "onlret", OFLAG, ONLRET },
	{ "cread", CFLAG, CREAD }, { "parenb", CFLAG, PARENB },
	{ "parodd", CFLAG, PARODD }, { "hupcl", CFLAG, HUPCL },
	{ "clocal", CFLAG, CLOCAL }, { "cstopb", CFLAG, CSTOPB },
	{ "isig", LFLAG, ISIG }, { "icanon", LFLAG, ICANON },
	{ "iexten", LFLAG, IEXTEN }, { "echo", LFLAG, ECHO },
	{ "echoe", LFLAG, ECHOE }, { "echok", LFLAG, ECHOK },
	{ "echonl", LFLAG, ECHONL }, { "noflsh", LFLAG, NOFLSH },
	{ "tostop", LFLAG, TOSTOP },
};

static const struct cc {
	const char	*name;
	int		index;
} ccs[] = {
	{ "intr", VINTR }, { "quit", VQUIT }, { "erase", VERASE },
	{ "kill", VKILL }, { "eof", VEOF }, { "eol", VEOL },
	{ "start", VSTART }, { "stop", VSTOP }, { "susp", VSUSP },
	{ "werase", VWERASE }, { "min", VMIN }, { "time", VTIME },
};

static tcflag_t *field(struct termios *t, enum field f)
{
	switch (f) {
	case IFLAG: return &t->c_iflag;
	case OFLAG: return &t->c_oflag;
	case CFLAG: return &t->c_cflag;
	default:    return &t->c_lflag;
	}
}

static void print_cc(cc_t c, bool numeric)
{
	if (numeric)
		printf("%u", c);
	else if (c == _POSIX_VDISABLE)
		printf("<undef>");
	else if (c == 0x7f)
		printf("^?");
	else if (c < 0x20)
		printf("^%c", c + '@');
	else
		printf("%c", c);
}

static void show(struct termios *t, bool all)
{
	struct winsize ws;

	printf("speed 38400 baud;");
	if (ioctl(0, TIOCGWINSZ, &ws) == 0)
		printf(" rows %u; columns %u;", ws.ws_row, ws.ws_col);
	putchar('\n');
	for (size_t i = 0; i < sizeof(ccs) / sizeof(ccs[0]); i++) {
		printf("%s = ", ccs[i].name);
		print_cc(t->c_cc[ccs[i].index],
		    ccs[i].index == VMIN || ccs[i].index == VTIME);
		printf(";%c", (i + 1) % 6 == 0 ? '\n' : ' ');
	}
	enum field last = IFLAG;
	for (size_t i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
		bool on = *field(t, flags[i].field) & flags[i].bit;
		if (!all && on)
			continue;
		if (flags[i].field != last) {
			putchar('\n');
			last = flags[i].field;
		}
		printf("%s%s ", on ? "" : "-", flags[i].name);
	}
	putchar('\n');
}

static void set_sane(struct termios *t)
{
	t->c_iflag = ICRNL | IXON;
	t->c_oflag = OPOST | ONLCR;
	t->c_cflag = (t->c_cflag & ~CSIZE) | CS8 | CREAD;
	t->c_lflag = ISIG | ICANON | IEXTEN | ECHO | ECHOE | ECHOK;
	t->c_cc[VINTR] = 3;
	t->c_cc[VQUIT] = 0x1c;
	t->c_cc[VERASE] = 0x7f;
	t->c_cc[VKILL] = 0x15;
	t->c_cc[VEOF] = 4;
	t->c_cc[VSUSP] = 0x1a;
	t->c_cc[VWERASE] = 0x17;
	t->c_cc[VMIN] = 1;
	t->c_cc[VTIME] = 0;
}

static cc_t parse_cc(const char *s, bool numeric)
{
	if (numeric)
		return (cc_t)atoi(s);
	if (strcmp(s, "undef") == 0 || strcmp(s, "^-") == 0)
		return _POSIX_VDISABLE;
	if (s[0] == '^' && s[1])
		return s[1] == '?' ? 0x7f : (cc_t)(s[1] & 0x1f);
	return (cc_t)s[0];
}

int main(int argc, char **argv)
{
	struct termios t;
	bool changed = false;

	if (tcgetattr(0, &t) < 0)
		err(1, "standard input");
	if (argc == 1) {
		show(&t, false);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "-a") == 0) {
		show(&t, true);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "-g") == 0) {
		printf("%x:%x:%x:%x", t.c_iflag, t.c_oflag, t.c_cflag, t.c_lflag);
		for (int i = 0; i < NCCS; i++)
			printf(":%x", t.c_cc[i]);
		putchar('\n');
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "size") == 0) {
		struct winsize ws;
		if (ioctl(0, TIOCGWINSZ, &ws) < 0)
			err(1, "TIOCGWINSZ");
		printf("%u %u\n", ws.ws_row, ws.ws_col);
		return 0;
	}

	for (int i = 1; i < argc; i++) {
		const char *a = argv[i];
		bool off = a[0] == '-';
		const char *name = off ? a + 1 : a;
		bool done = false;

		/* A saved setting from "stty -g". */
		unsigned v[4 + NCCS];
		if (strchr(a, ':')) {
			const char *p = a;
			int k = 0;
			for (; k < 4 + NCCS && *p; k++) {
				v[k] = strtoul(p, (char **)&p, 16);
				if (*p == ':')
					p++;
			}
			if (k != 4 + NCCS)
				errx(1, "invalid saved setting");
			t.c_iflag = v[0];
			t.c_oflag = v[1];
			t.c_cflag = v[2];
			t.c_lflag = v[3];
			for (int c = 0; c < NCCS; c++)
				t.c_cc[c] = v[4 + c];
			changed = true;
			continue;
		}
		for (size_t f = 0; f < sizeof(flags) / sizeof(flags[0]); f++) {
			if (strcmp(flags[f].name, name) != 0)
				continue;
			tcflag_t *fld = field(&t, flags[f].field);
			*fld = off ? *fld & ~flags[f].bit : *fld | flags[f].bit;
			done = changed = true;
		}
		for (size_t c = 0; !done && c < sizeof(ccs) / sizeof(ccs[0]);
		    c++) {
			if (strcmp(ccs[c].name, a) != 0)
				continue;
			if (++i >= argc)
				errx(1, "missing argument to '%s'", a);
			t.c_cc[ccs[c].index] = parse_cc(argv[i],
			    ccs[c].index == VMIN || ccs[c].index == VTIME);
			done = changed = true;
		}
		if (done)
			continue;
		if (strcmp(a, "sane") == 0) {
			set_sane(&t);
		} else if (strcmp(a, "raw") == 0) {
			cfmakeraw(&t);
		} else if (strcmp(a, "-raw") == 0 || strcmp(a, "cooked") == 0) {
			t.c_iflag |= BRKINT | ICRNL | IXON;
			t.c_oflag |= OPOST;
			t.c_lflag |= ISIG | ICANON;
		} else if (strcmp(a, "rows") == 0 || strcmp(a, "cols") == 0 ||
		    strcmp(a, "columns") == 0) {
			struct winsize ws;
			if (++i >= argc)
				errx(1, "missing argument to '%s'", a);
			ioctl(0, TIOCGWINSZ, &ws);
			if (a[0] == 'r')
				ws.ws_row = atoi(argv[i]);
			else
				ws.ws_col = atoi(argv[i]);
			if (ioctl(0, TIOCSWINSZ, &ws) < 0)
				err(1, "TIOCSWINSZ");
			continue;
		} else {
			errx(1, "invalid argument '%s'", a);
		}
		changed = true;
	}
	if (changed && tcsetattr(0, TCSADRAIN, &t) < 0)
		err(1, "tcsetattr");
	return 0;
}
