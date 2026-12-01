# SPDX-License-Identifier: BSD-2-Clause
# Pixel manipulation library used by the X server and cairo.
NAME=pixman
VERSION=0.46.4
URL=https://deb.debian.org/debian/pool/main/p/pixman/pixman_0.46.4.orig.tar.gz
SHA256=d09c44ebc3bd5bee7021c79f922fe8fb2fb57f7320f55e97ff9914d2346a591c
DEPENDS=""

build() {
	# The SIMD paths need SSE2 or newer, beyond the i686 baseline.
	meson_build -Dmmx=disabled -Dsse2=disabled -Dssse3=disabled \
	    -Dgtk=disabled -Dlibpng=disabled -Dtests=disabled -Ddemos=disabled
}

install() {
	meson_install
}
