# SPDX-License-Identifier: BSD-2-Clause
# Font discovery and configuration.
NAME=fontconfig
VERSION=2.17.1
URL=https://deb.debian.org/debian/pool/main/f/fontconfig/fontconfig_2.17.1.orig.tar.gz
SHA256=f07504cef87f171ee1748352e2df9b9f125352f620fa0d03a9284306ea2c40a4
DEPENDS="freetype expat"

build() {
	meson_build -Ddoc=disabled -Dtests=disabled -Dtools=enabled \
	    -Dcache-build=disabled -Dnls=disabled -Dxml-backend=expat
}

install() {
	meson_install
}
