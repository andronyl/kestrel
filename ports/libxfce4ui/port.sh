# SPDX-License-Identifier: BSD-2-Clause
# XFCE's widget library.
NAME=libxfce4ui
VERSION=4.20.2
URL=https://deb.debian.org/debian/pool/main/libx/libxfce4ui/libxfce4ui_4.20.2.orig.tar.bz2
SHA256=5d3d67b1244a10cee0e89b045766c05fe1035f7938f0410ac6a3d8222b5df907
DEPENDS="xfconf gtk3 libsm startup-notification"

build() {
	gnu_configure --disable-introspection --disable-vala \
	    --disable-gtk-doc --disable-glibtop --disable-gudev \
	    --enable-startup-notification --with-vendor-info=Kestrel
	gnu_make
}

install() {
	gnu_install
}
