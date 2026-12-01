# SPDX-License-Identifier: BSD-2-Clause
# The freedesktop.org menu library XFCE uses.
NAME=garcon
VERSION=4.20.0
URL=https://deb.debian.org/debian/pool/main/g/garcon/garcon_4.20.0.orig.tar.bz2
SHA256=7fb8517c12309ca4ddf8b42c34bc0c315e38ea077b5442bfcc4509415feada8f
DEPENDS="libxfce4ui"

build() {
	gnu_configure --disable-introspection --disable-gtk-doc
	gnu_make
}

install() {
	gnu_install
}
