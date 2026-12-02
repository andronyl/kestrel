# SPDX-License-Identifier: BSD-2-Clause
# A small, friendly text editor.
NAME=nano
VERSION=9.3
URL=https://deb.debian.org/debian/pool/main/n/nano/nano_9.3.orig.tar.xz
SHA256=a9affc52c9596ee0682bcdd4ceb3c0b235eb221d83d733dfd9b0dff45897cb0d
DEPENDS="ncurses"

build() {
	gnu_configure --disable-nls --enable-utf8
	gnu_make
}

install() {
	gnu_install
}
