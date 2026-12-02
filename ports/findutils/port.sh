# SPDX-License-Identifier: BSD-2-Clause
# GNU find and xargs.
NAME=findutils
VERSION=4.11.0
URL=https://deb.debian.org/debian/pool/main/f/findutils/findutils_4.11.0.orig.tar.xz
SHA256=bfd19cb06cc71f3352d567e90284d8cdac02ac89774bbeadf0b533b0c11432fd
DEPENDS=""

build() {
	gnu_configure --disable-nls
	gnu_make
}

install() {
	gnu_install
}
