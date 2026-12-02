# SPDX-License-Identifier: BSD-2-Clause
# Line editing for interactive programs.
NAME=readline
VERSION=8.3
URL=https://deb.debian.org/debian/pool/main/r/readline/readline_8.3.orig.tar.gz
SHA256=fe5383204467828cd495ee8d1d3c037a7eba1389c22bc6a041f627976f9061cc
DEPENDS="ncurses"

build() {
	gnu_configure --with-curses
	gnu_make
}

install() {
	gnu_install
}
