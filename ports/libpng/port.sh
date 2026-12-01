# SPDX-License-Identifier: BSD-2-Clause
# PNG image library.
NAME=libpng
VERSION=1.6.58
URL=https://deb.debian.org/debian/pool/main/libp/libpng1.6/libpng1.6_1.6.58.orig.tar.gz
SHA256=a9d4df463d36a6e5f9c29bd6f4967312d17e996c1854f3511f833924eb1993cf
DEPENDS="zlib"

build() {
	gnu_configure --enable-hardware-optimizations=no
	gnu_make
}

install() {
	gnu_install
}
