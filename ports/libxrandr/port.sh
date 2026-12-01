# SPDX-License-Identifier: BSD-2-Clause
# X Resize, Rotate and Reflect extension library.
NAME=libxrandr
VERSION=1.5.4
URL=https://deb.debian.org/debian/pool/main/libx/libxrandr/libxrandr_1.5.4.orig.tar.gz
SHA256=c72c94dc3373512ceb67f578952c5d10915b38cc9ebb0fd176a49857b8048e22
DEPENDS="libxext libxrender"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
