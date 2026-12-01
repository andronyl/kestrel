# SPDX-License-Identifier: BSD-2-Clause
# X Toolkit Intrinsics.
NAME=libxt
VERSION=1.2.1
URL=https://deb.debian.org/debian/pool/main/libx/libxt/libxt_1.2.1.orig.tar.gz
SHA256=6da1bfa9dd0ed87430a5ce95b129485086394df308998ebe34d98e378e3dfb33
DEPENDS="libsm libx11"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
