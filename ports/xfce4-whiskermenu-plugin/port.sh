# SPDX-License-Identifier: BSD-2-Clause
# An application menu for the XFCE panel, with search.
NAME=xfce4-whiskermenu-plugin
VERSION=2.10.1
URL=https://deb.debian.org/debian/pool/main/x/xfce4-whiskermenu-plugin/xfce4-whiskermenu-plugin_2.10.1.orig.tar.xz
SHA256=8b5a777a5d9df1f1c39b109ba8b2d045cb2cc02c41a9a297aa00dcb2a4520530
DEPENDS="exo garcon glib gtk3 libxfce4ui libxfce4util xfce4-panel xfconf"

build() {
	meson_build -Daccountsservice=disabled -Dgtk-layer-shell=disabled
}

install() {
	meson_install
}
