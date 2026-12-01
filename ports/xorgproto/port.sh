# SPDX-License-Identifier: BSD-2-Clause
# X Window System protocol headers.
NAME=xorgproto
VERSION=2025.1
URL=https://deb.debian.org/debian/pool/main/x/xorgproto/xorgproto_2025.1.orig.tar.gz
SHA256=d6f89f65bafb8c9b735e0515882b8a1511e8e864dde5e9513e191629369f2256
DEPENDS=""
BUILD_ONLY=yes

build() {
	meson_build -Dlegacy=false
}

install() {
	meson_install
}
