# SPDX-License-Identifier: BSD-2-Clause
# X Athena widgets, used by xterm.
NAME=libxaw
VERSION=1.0.16
URL=https://deb.debian.org/debian/pool/main/libx/libxaw/libxaw_1.0.16.orig.tar.gz
SHA256=012f90adf8739f2f023d63a5fee1528949cf2aba92ef7ac1abcfc2ae9cf28798
DEPENDS="libxmu libxpm"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
