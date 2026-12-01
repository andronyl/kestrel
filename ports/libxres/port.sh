# SPDX-License-Identifier: BSD-2-Clause
# X resource extension library.
NAME=libxres
VERSION=1.2.1
URL=https://deb.debian.org/debian/pool/main/libx/libxres/libxres_1.2.1.orig.tar.gz
SHA256=918fb33c3897b389a1fbb51571c5c04c6b297058df286d8b48faa5af85e88bcc
DEPENDS="libxext"

build() {
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
