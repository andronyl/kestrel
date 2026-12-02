# SPDX-License-Identifier: BSD-2-Clause
# The GNU Bourne-Again shell.
NAME=bash
VERSION=5.3
URL=https://deb.debian.org/debian/pool/main/b/bash/bash_5.3.orig.tar.xz
SHA256=a70de6bb41f5e192534a5a1836b1d7fad9a8d4818a6e1506d70f38441552c17a
DEPENDS=""

build() {
	gnu_configure --without-bash-malloc --enable-readline \
	    --with-installed-readline=no
	gnu_make
}

install() {
	gnu_install
}
