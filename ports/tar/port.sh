# SPDX-License-Identifier: BSD-2-Clause
# GNU tar.
NAME=tar
VERSION=1.35
URL=https://deb.debian.org/debian/pool/main/t/tar/tar_1.35+dfsg.orig.tar.xz
SHA256=9ae57e981c1e73c0eebc2b26c9b0c4497fe310ef1d516ea430efb5470b71f7a8
DEPENDS=""

build() {
	gnu_configure --disable-nls --disable-acl --without-selinux --without-xattrs
	gnu_make
}

install() {
	gnu_install
}
