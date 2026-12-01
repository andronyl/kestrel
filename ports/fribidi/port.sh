# SPDX-License-Identifier: BSD-2-Clause
# Unicode bidirectional text algorithm, for Pango.
NAME=fribidi
VERSION=1.0.16
URL=https://deb.debian.org/debian/pool/main/f/fribidi/fribidi_1.0.16.orig.tar.xz
SHA256=1b1cde5b235d40479e91be2f0e88a309e3214c8ab470ec8a2744d82a5a9ea05c
DEPENDS=""

build() {
	meson_build -Ddocs=false -Dtests=false -Dbin=false
}

install() {
	meson_install
}
