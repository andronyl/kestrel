/* SPDX-License-Identifier: BSD-2-Clause */
/* Terminfo low-level interface (X/Open Curses), backed by the same
 * built-in terminal descriptions as <termcap.h>. */
#ifndef _TERM_H
#define _TERM_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <termcap.h>

#define OK	0
#define ERR	(-1)

typedef struct terminal TERMINAL;
extern TERMINAL *cur_term;

int setupterm(const char *term, int fd, int *errret);
int del_curterm(TERMINAL *t);
char *tigetstr(const char *name);
int tigetnum(const char *name);
int tigetflag(const char *name);
char *tparm(const char *str, ...);
char *tiparm(const char *str, ...);
int putp(const char *str);

__END_DECLS

#endif
