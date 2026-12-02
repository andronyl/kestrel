# SPDX-License-Identifier: BSD-2-Clause
# GNU patch.
NAME=patch
VERSION=2.8.1
URL=https://deb.debian.org/debian/pool/main/p/patch/patch_2.8.1.orig.tar.xz
SHA256=3240c7959c5347c8ed347e3c4201c0337bf4240d5cf09d68889e58eeaba30e17
DEPENDS=""

build() {
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
