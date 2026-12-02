# SPDX-License-Identifier: BSD-2-Clause
# GNU tar.
NAME=tar
VERSION=1.35
URL=https://ftp.gnu.org/gnu/tar/tar-1.35.tar.xz
SHA256=4d62ff37342ec7aed748535323930c7cf94acf71c3591882b26a7ea50f3edc16
DEPENDS=""

build() {
	gnu_configure --disable-nls --disable-acl --without-selinux --without-xattrs
	gnu_make
}

install() {
	gnu_install
}
