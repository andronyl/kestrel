# SPDX-License-Identifier: BSD-2-Clause
# X pixmap library.
NAME=libxpm
VERSION=3.5.17
URL=https://deb.debian.org/debian/pool/main/libx/libxpm/libxpm_3.5.17.orig.tar.gz
SHA256=959466c7dfcfcaa8a65055bfc311f74d4c43d9257900f85ab042604d286df0c6
DEPENDS="libxt libxext"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
