# SPDX-License-Identifier: BSD-2-Clause
# Standard X bitmaps (headers), used by xsetroot.
NAME=xbitmaps
VERSION=1.1.1
URL=https://deb.debian.org/debian/pool/main/x/xbitmaps/xbitmaps_1.1.1.orig.tar.gz
SHA256=3bc89e05be4179ce4d3dbba1ae554da4591d41f7a489d9e2735a18cfd8378188
DEPENDS=""
BUILD_ONLY=yes

build() {
	gnu_configure
}

install() {
	gnu_install
}
