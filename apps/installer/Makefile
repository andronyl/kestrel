# SPDX-License-Identifier: BSD-2-Clause
# The graphical installer.  Built by ports/kestrel-installer, which sets
# CC and PKG_CONFIG for the Kestrel sysroot.
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2
CFLAGS += -Wall -Wextra -Wno-unused-parameter $(shell $(PKG_CONFIG) --cflags gtk+-3.0)
LIBS = $(shell $(PKG_CONFIG) --libs gtk+-3.0)
DESTDIR ?=
PREFIX = /usr

kestrel-installer: installer.c
	$(CC) $(CFLAGS) -o $@ installer.c $(LIBS)

install: kestrel-installer
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/share/applications
	cp kestrel-installer $(DESTDIR)$(PREFIX)/bin/
	cp kestrel-installer.desktop $(DESTDIR)$(PREFIX)/share/applications/
