# SPDX-License-Identifier: BSD-2-Clause
# Xlib, the core X client library.
NAME=libx11
VERSION=1.8.14
URL=https://deb.debian.org/debian/pool/main/libx/libx11/libx11_1.8.14.orig.tar.gz
SHA256=ebb8a58549ddde50aa2e742b3b256557f451053d173be8dbfc2e8ac078eee1d6
DEPENDS="xorgproto xtrans libxcb"

build() {
	# Cross-compiling: the keysym table generator runs on the build host.
	gnu_configure --disable-specs --without-xmlto --without-fop \
	    --disable-ipv6 --disable-loadable-i18n \
	    --enable-malloc0returnsnull=no
	gnu_make
}

install() {
	gnu_install
}
