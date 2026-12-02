# SPDX-License-Identifier: BSD-2-Clause
# GNU make.
NAME=make
VERSION=4.4.1
URL=https://deb.debian.org/debian/pool/main/m/make-dfsg/make-dfsg_4.4.1.orig.tar.xz
SHA256=3b16b00ea1079af9f8096bbc71ff7cc00c249fc6a862003da3c42308a0adb0fe
DEPENDS=""

build() {
	gnu_configure --disable-nls --without-guile
	gnu_make
}

install() {
	gnu_install
}
