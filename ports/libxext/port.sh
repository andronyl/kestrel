# SPDX-License-Identifier: BSD-2-Clause
# X11 miscellaneous extensions library.
NAME=libxext
VERSION=1.3.4
URL=https://deb.debian.org/debian/pool/main/libx/libxext/libxext_1.3.4.orig.tar.gz
SHA256=8ef0789f282826661ff40a8eef22430378516ac580167da35cc948be9041aac1
DEPENDS="libx11"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
