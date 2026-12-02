# SPDX-License-Identifier: BSD-2-Clause
# Terminal handling (curses) and the terminfo database.
NAME=ncurses
VERSION=6.6
URL=https://deb.debian.org/debian/pool/main/n/ncurses/ncurses_6.6+20260608.orig.tar.gz
SHA256=3b91eb714ba61b9ebfcfe09cf8e7c1c45cf2e8a6282f5887fb942db514ae93bd
DEPENDS=""

build() {
	gnu_configure --with-shared --without-normal --without-debug --enable-widec \
	    --without-ada --without-cxx-binding --without-tests \
	    --without-manpages --with-terminfo-dirs=/usr/share/terminfo \
	    --with-default-terminfo-dir=/usr/share/terminfo --enable-pc-files \
	    --with-pkg-config-libdir=/usr/lib/pkgconfig --disable-stripping
	gnu_make
}

install() {
	gnu_install
}
