# SPDX-License-Identifier: BSD-2-Clause
# X Composite extension library.
NAME=libxcomposite
VERSION=0.4.6
URL=https://deb.debian.org/debian/pool/main/libx/libxcomposite/libxcomposite_0.4.6.orig.tar.gz
SHA256=3599dfcd96cd48d45e6aeb08578aa27636fa903f480f880c863622c2b352d076
DEPENDS="libxfixes"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
