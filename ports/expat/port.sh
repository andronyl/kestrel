# SPDX-License-Identifier: BSD-2-Clause
# XML parser, used by D-Bus and fontconfig.
NAME=expat
VERSION=2.10.0
URL=https://deb.debian.org/debian/pool/main/e/expat/expat_2.10.0.orig.tar.gz
SHA256=b3644a12f62d7762b62c444f69d169ba0234f13138d0240244bca64cbe35286f
DEPENDS=""

build() {
	cd "$src/expat"
	gnu_autoreconf
	gnu_configure --without-docbook --without-examples --without-tests
	gnu_make
}

install() {
	cd "$src/expat"
	gnu_install
}
