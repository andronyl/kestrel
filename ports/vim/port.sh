# SPDX-License-Identifier: BSD-2-Clause
# Vi IMproved, the text editor.
NAME=vim
VERSION=9.2.1417
URL=https://deb.debian.org/debian/pool/main/v/vim/vim_9.2.1417.orig.tar.xz
SHA256=779f3d749db22454b6483c3ad5d2d9f5231703f01397b3e6644576316d5acf74
DEPENDS="ncurses"

build() {
	gnu_configure --with-features=normal --enable-gui=no --without-x --disable-nls \
	    --with-tlib=ncursesw --disable-acl --disable-gpm \
	    --disable-sysmouse
	gnu_make
}

install() {
	gnu_install
}
