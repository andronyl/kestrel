# SPDX-License-Identifier: BSD-2-Clause
# X Record and XTest extension library.
NAME=libxtst
VERSION=1.2.5
URL=https://deb.debian.org/debian/pool/main/libx/libxtst/libxtst_1.2.5.orig.tar.gz
SHA256=244ba6e1c5ffa44f1ba251affdfa984d55d99c94bb925a342657e5e7aaf6d39c
DEPENDS="libxi"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
