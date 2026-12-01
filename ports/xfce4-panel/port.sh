# SPDX-License-Identifier: BSD-2-Clause
# XFCE's panel.
NAME=xfce4-panel
VERSION=4.20.8
URL=https://deb.debian.org/debian/pool/main/x/xfce4-panel/xfce4-panel_4.20.8.orig.tar.bz2
SHA256=d69cb1f377953aeb1fb9bdbcef12c246bea66586e3f2868f3b758e0e8ce3d3fe
DEPENDS="garcon exo libxfce4windowing"

build() {
	meson_build -Dintrospection=false -Dvala=disabled -Dgtk-doc=false \
	    -Dwayland=disabled -Dx11=enabled -Ddbusmenu=disabled \
	    -Dgtk-layer-shell=disabled
}

install() {
	meson_install
}
