# SPDX-License-Identifier: BSD-2-Clause
# The GNU core utilities.
NAME=coreutils
VERSION=9.12
URL=https://deb.debian.org/debian/pool/main/c/coreutils/coreutils_9.12.orig.tar.xz
SHA256=a480198559733e9b3da999e90543ac6f888a2caa544d8d664c5a1f17e528e210
DEPENDS=""

build() {
	gnu_configure --disable-nls --enable-no-install-program=kill,uptime,hostname \
	    --without-selinux --disable-acl --disable-xattr
	gnu_make
}

install() {
	gnu_install
}
