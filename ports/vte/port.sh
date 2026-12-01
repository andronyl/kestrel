# SPDX-License-Identifier: BSD-2-Clause
# The terminal widget xfce4-terminal is built on.
NAME=vte
VERSION=0.84.1
URL=https://deb.debian.org/debian/pool/main/v/vte2.91/vte2.91_0.84.1.orig.tar.xz
SHA256=9604a451fdab2fee13807732f78bfeb7660f7a5d603cb7a5a0295d1568701b6c
DEPENDS="gtk3 lz4 simdutf fmt fast-float pcre2 libcxx"

build() {
	meson_build -Dgtk3=true -Dgtk4=false -Dgnutls=false -Dicu=false \
	    -Dgir=false -Dvapi=false -Ddocs=false -Dglade=false -Dapp=false \
	    -D_systemd=false -Dfribidi=true -Da11y=true
}

install() {
	meson_install
}
