/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Termcap interface.  Kestrel has no terminal database on disk: the
 * entries for the terminals it knows (its own console and the xterm
 * family) are compiled into libc.
 */
#ifndef _TERMCAP_H
#define _TERMCAP_H

#include <bits/cdefs.h>
__BEGIN_DECLS

extern char PC;
extern char *UP;
extern char *BC;
extern short ospeed;

int tgetent(char *bp, const char *name);
int tgetflag(const char *id);
int tgetnum(const char *id);
char *tgetstr(const char *id, char **area);
char *tgoto(const char *cap, int col, int row);
int tputs(const char *str, int affcnt, int (*putc)(int));

__END_DECLS

#endif
