# SPDX-License-Identifier: BSD-2-Clause
# X authorization file routines.
NAME=libxau
VERSION=1.0.11
URL=https://deb.debian.org/debian/pool/main/libx/libxau/libxau_1.0.11.orig.tar.gz
SHA256=3a321aaceb803577a4776a5efe78836eb095a9e44bbc7a465d29463e1a14f189
DEPENDS="xorgproto"

build() {
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
