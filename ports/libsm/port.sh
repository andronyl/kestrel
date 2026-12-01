# SPDX-License-Identifier: BSD-2-Clause
# X Session Management library.
NAME=libsm
VERSION=1.2.6
URL=https://deb.debian.org/debian/pool/main/libs/libsm/libsm_1.2.6.orig.tar.gz
SHA256=166b4b50d606cdd83f1ddc61b5b9162600034f848b3e32ccbb0e63536b7d6cdd
DEPENDS="libice"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
