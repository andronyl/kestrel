# SPDX-License-Identifier: BSD-2-Clause
# The X terminal emulator.
NAME=xterm
VERSION=398
URL=https://deb.debian.org/debian/pool/main/x/xterm/xterm_398.orig.tar.gz
SHA256=f679bd45f97063f10a880ecf7fc1611a9a03e8c8b98f063e99e0a079e87ee968
DEPENDS="libxaw"

build() {
	# The terminal description comes from libc's termcap.
	gnu_configure --disable-setuid --disable-setgid --without-xft \
	    --disable-freetype --without-utempter --disable-wide-chars \
	    --with-tty-group=tty --disable-tek4014 --enable-ansi-color \
	    --enable-256-color --with-termcap --disable-rpath-hack
	gnu_make
}

install() {
	gnu_install
}
