# SPDX-License-Identifier: BSD-2-Clause
# xinit and startx: start an X server and the first clients.
NAME=xinit
VERSION=1.4.2
URL=https://deb.debian.org/debian/pool/main/x/xinit/xinit_1.4.2.orig.tar.gz
SHA256=9121c9162f6dedab1229a8c4ed4021c4d605699cb0da580ac2ee1b0c96b3f60e
DEPENDS="libx11"

build() {
	gnu_configure --with-xinitdir=/etc/X11/xinit
	gnu_make
}

install() {
	gnu_install
}
