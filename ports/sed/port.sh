# SPDX-License-Identifier: BSD-2-Clause
# GNU sed.
NAME=sed
VERSION=4.9
URL=https://deb.debian.org/debian/pool/main/s/sed/sed_4.9.orig.tar.xz
SHA256=6e226b732e1cd739464ad6862bd1a1aba42d7982922da7a53519631d24975181
DEPENDS=""

build() {
	gnu_configure --disable-nls --disable-acl
	gnu_make
}

install() {
	gnu_install
}
