# SPDX-License-Identifier: BSD-2-Clause
# Xinerama extension library.
NAME=libxinerama
VERSION=1.1.4
URL=https://deb.debian.org/debian/pool/main/libx/libxinerama/libxinerama_1.1.4.orig.tar.gz
SHA256=64de45e18cc76b8e703cb09b3c9d28bd16e3d05d5cd99f2d630de2d62c3acc18
DEPENDS="libxext"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
