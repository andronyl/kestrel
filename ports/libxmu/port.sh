# SPDX-License-Identifier: BSD-2-Clause
# X miscellaneous utility library.
NAME=libxmu
VERSION=1.1.3
URL=https://deb.debian.org/debian/pool/main/libx/libxmu/libxmu_1.1.3.orig.tar.gz
SHA256=5bd9d4ed1ceaac9ea023d86bf1c1632cd3b172dce4a193a72a94e1d9df87a62e
DEPENDS="libxt libxext"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
