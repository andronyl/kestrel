# SPDX-License-Identifier: BSD-2-Clause
# Font encoding library.
NAME=libfontenc
VERSION=1.1.10
URL=https://deb.debian.org/debian/pool/main/libf/libfontenc/libfontenc_1.1.10.orig.tar.gz
SHA256=39ef163e175406a04858a144be1082d5eb9e060345490657f9e393b55be5dfff
DEPENDS="zlib xorgproto"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
