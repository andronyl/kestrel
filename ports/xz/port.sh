# SPDX-License-Identifier: BSD-2-Clause
# XZ and LZMA compression.
NAME=xz
VERSION=5.8.4
URL=https://deb.debian.org/debian/pool/main/x/xz-utils/xz-utils_5.8.4.orig.tar.xz
SHA256=4ce24038fd4221e0d13bc1a2de7a4db56e90b92b3bf75321f6c14be73f65de4b
DEPENDS=""

build() {
	gnu_configure --disable-nls --disable-doc
	gnu_make
}

install() {
	gnu_install
}
