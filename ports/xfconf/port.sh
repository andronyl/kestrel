# SPDX-License-Identifier: BSD-2-Clause
# XFCE's settings store, a D-Bus service.
NAME=xfconf
VERSION=4.20.0
URL=https://deb.debian.org/debian/pool/main/x/xfconf/xfconf_4.20.0.orig.tar.bz2
SHA256=8bc43c60f1716b13cf35fc899e2a36ea9c6cdc3478a8f051220eef0f53567efd
DEPENDS="libxfce4util dbus"

build() {
	gnu_configure --disable-introspection --disable-vala \
	    --disable-gtk-doc --disable-gsettings-backend
	gnu_make
}

install() {
	gnu_install
}
