# SPDX-License-Identifier: BSD-2-Clause
# XML descriptions of the X protocol, from which libxcb is generated.
NAME=xcb-proto
VERSION=1.17.0
URL=https://deb.debian.org/debian/pool/main/x/xcb-proto/xcb-proto_1.17.0.orig.tar.gz
SHA256=392d3c9690f8c8202a68fdb89c16fd55159ab8d65000a6da213f4a1576e97a16
DEPENDS=""
BUILD_ONLY=yes

build() {
	gnu_configure
}

install() {
	gnu_install
}
