# SPDX-License-Identifier: BSD-2-Clause
# XKB keymap file library, for xkbcomp.
NAME=libxkbfile
VERSION=1.1.0
URL=https://deb.debian.org/debian/pool/main/libx/libxkbfile/libxkbfile_1.1.0.orig.tar.gz
SHA256=2a92adda3992aa7cbad758ef0b8dfeaedebb49338b772c64ddf369d78c1c51d3
DEPENDS="libx11"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
