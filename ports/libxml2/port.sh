# SPDX-License-Identifier: BSD-2-Clause
# XML parsing library.
NAME=libxml2
VERSION=2.15.4
URL=https://deb.debian.org/debian/pool/main/libx/libxml2/libxml2_2.15.4+dfsg.orig.tar.xz
SHA256=5868d20db42ee21e4881bc53050c7fa226286a277cb3d0543f76b81f7571e934
DEPENDS="zlib"

build() {
	meson_build -Dpython=disabled -Dicu=disabled -Dzlib=enabled \
	    -Dreadline=disabled -Dhistory=disabled -Ddocs=disabled
}

install() {
	meson_install
}
