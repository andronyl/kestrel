# SPDX-License-Identifier: BSD-2-Clause
# X font rasterisation library (libXfont2), for the X server.
NAME=libxfont
VERSION=2.0.10
URL=https://deb.debian.org/debian/pool/main/libx/libxfont/libxfont_2.0.10.orig.tar.gz
SHA256=f43ccbc4c65f24ee1d5130cf96e0f2146f34c41461d461625804df995809f5e5
DEPENDS="libfontenc freetype xtrans"

build() {
	# Bitmap fonts (PCF, compressed with gzip) only; no FreeType yet.
	gnu_configure --disable-devel-docs --disable-freetype \
	    --disable-ipv6 --disable-tcp-transport --enable-unix-transport
	gnu_make
}

install() {
	gnu_install
}
