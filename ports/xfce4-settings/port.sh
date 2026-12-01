# SPDX-License-Identifier: BSD-2-Clause
# XFCE's settings manager and daemon.
NAME=xfce4-settings
VERSION=4.20.5
URL=https://deb.debian.org/debian/pool/main/x/xfce4-settings/xfce4-settings_4.20.5.orig.tar.bz2
SHA256=a5fbe0e511cce29d603320ade575ad4001bd570e60f37760233237ba478affe8
DEPENDS="exo garcon libxfce4ui"

build() {
	gnu_configure --disable-upower-glib --disable-libnotify \
	    --disable-colord --disable-libxklavier --disable-xcursor \
	    --disable-wayland --enable-x11 --disable-gudev --enable-xrandr
	gnu_make
}

install() {
	gnu_install
}
