# SPDX-License-Identifier: BSD-2-Clause
# The notification daemon for XFCE.
NAME=xfce4-notifyd
VERSION=0.9.7
URL=https://deb.debian.org/debian/pool/main/x/xfce4-notifyd/xfce4-notifyd_0.9.7.orig.tar.bz2
SHA256=170d18fd5f40cce823ffc7ae3d7e21644007c3f45808ab4835f0401d21b3516a
DEPENDS="glib gtk3 libnotify libx11 libxfce4ui libxfce4util sqlite xfce4-panel xfconf"

build() {
	meson_build -Dx11=enabled -Dwayland=disabled -Dsound=disabled \
	    -Dsystemd=disabled -Dtests=false
}

install() {
	meson_install
}
