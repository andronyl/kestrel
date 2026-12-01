# SPDX-License-Identifier: BSD-2-Clause
# X Fixes extension library.
NAME=libxfixes
VERSION=6.0.0
URL=https://deb.debian.org/debian/pool/main/libx/libxfixes/libxfixes_6.0.0.orig.tar.gz
SHA256=82045da5625350838390c9440598b90d69c882c324ca92f73af9f0e992cb57c7
DEPENDS="libx11"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
