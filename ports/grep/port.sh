# SPDX-License-Identifier: BSD-2-Clause
# GNU grep.
NAME=grep
VERSION=3.12
URL=https://deb.debian.org/debian/pool/main/g/grep/grep_3.12.orig.tar.xz
SHA256=2649b27c0e90e632eadcd757be06c6e9a4f48d941de51e7c0f83ff76408a07b9
DEPENDS=""

build() {
	gnu_configure --disable-nls
	gnu_make
}

install() {
	gnu_install
}
