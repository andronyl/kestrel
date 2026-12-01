# SPDX-License-Identifier: BSD-2-Clause
# Inter-Client Exchange library, for session management.
NAME=libice
VERSION=1.1.1
URL=https://deb.debian.org/debian/pool/main/libi/libice/libice_1.1.1.orig.tar.gz
SHA256=04fbd34a11ba08b9df2e3cdb2055c2e3c1c51b3257f683d7fcf42dabcf8e1210
DEPENDS="xorgproto xtrans"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
