# SPDX-License-Identifier: BSD-2-Clause
# GNU diff, cmp, diff3 and sdiff.
NAME=diffutils
VERSION=3.12
URL=https://deb.debian.org/debian/pool/main/d/diffutils/diffutils_3.12.orig.tar.xz
SHA256=7c8b7f9fc8609141fdea9cece85249d308624391ff61dedaf528fcb337727dfd
DEPENDS=""

build() {
	gnu_configure --disable-nls
	gnu_make
}

install() {
	gnu_install
}
