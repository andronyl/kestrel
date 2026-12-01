# SPDX-License-Identifier: BSD-2-Clause
# X Damage extension library.
NAME=libxdamage
VERSION=1.1.6
URL=https://deb.debian.org/debian/pool/main/libx/libxdamage/libxdamage_1.1.6.orig.tar.gz
SHA256=2afcc139eb6eb926ffe344494b1fc023da25def42874496e6e6d3aa8acef8595
DEPENDS="libxfixes"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
