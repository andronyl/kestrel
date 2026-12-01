# SPDX-License-Identifier: BSD-2-Clause
# X Render extension library.
NAME=libxrender
VERSION=0.9.13
URL=https://deb.debian.org/debian/pool/main/libx/libxrender/libxrender_0.9.13.orig.tar.gz
SHA256=bf264b683d1e49ff9a6bc03af13baa430a556d943731a2b1ac2439dae4fea205
DEPENDS="libx11"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
