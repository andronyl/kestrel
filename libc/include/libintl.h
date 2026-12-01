/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Message translation.  Kestrel has no message catalogues, so every
 * message comes back as given, but programs written for gettext work.
 */
#ifndef _LIBINTL_H
#define _LIBINTL_H

#include <bits/cdefs.h>
__BEGIN_DECLS

char *gettext(const char *msgid);
char *dgettext(const char *domain, const char *msgid);
char *dcgettext(const char *domain, const char *msgid, int category);
char *ngettext(const char *msgid, const char *plural, unsigned long n);
char *dngettext(const char *domain, const char *msgid, const char *plural,
    unsigned long n);
char *dcngettext(const char *domain, const char *msgid, const char *plural,
    unsigned long n, int category);
char *textdomain(const char *domain);
char *bindtextdomain(const char *domain, const char *dir);
char *bind_textdomain_codeset(const char *domain, const char *codeset);

__END_DECLS

#endif
