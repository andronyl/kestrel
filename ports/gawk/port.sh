# SPDX-License-Identifier: BSD-2-Clause
# GNU awk.
NAME=gawk
VERSION=5.3.2
URL=https://deb.debian.org/debian/pool/main/g/gawk/gawk_5.3.2.orig.tar.xz
SHA256=3b2a95bc6de68e2dc833ce547e366d62001274f8b892c6424f34f70d321cda70
DEPENDS=""

build() {
	gnu_configure --disable-nls --disable-extensions
	gnu_make
}

install() {
	gnu_install
}
