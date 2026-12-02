# SPDX-License-Identifier: BSD-2-Clause
# Reading EXIF data from photographs, for Ristretto.
NAME=libexif
VERSION=0.6.26
URL=https://deb.debian.org/debian/pool/main/libe/libexif/libexif_0.6.26.orig.tar.gz
SHA256=c759d7f2a3977dc1ab693b410745fd525ff1d9c4efdaa24b4ab4b013e4c9b84a
DEPENDS=""

build() {
	gnu_autoreconf
	gnu_configure --disable-nls --disable-docs
	gnu_make
}

install() {
	gnu_install
}
