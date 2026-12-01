# SPDX-License-Identifier: BSD-2-Clause
# X cursor management library.
NAME=libxcursor
VERSION=1.2.3
URL=https://deb.debian.org/debian/pool/main/libx/libxcursor/libxcursor_1.2.3.orig.tar.gz
SHA256=74e72da27e61cc2cfd2e267c14f500ea47775850048ee0b00362a55c9b60ee9b
DEPENDS="libxrender libxfixes"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
