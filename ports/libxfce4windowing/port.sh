# SPDX-License-Identifier: BSD-2-Clause
# XFCE's window system abstraction, which the panel uses.
NAME=libxfce4windowing
VERSION=4.20.7
URL=https://deb.debian.org/debian/pool/main/libx/libxfce4windowing/libxfce4windowing_4.20.7.orig.tar.bz2
SHA256=01320b279648ab5b13263f8d260bc5958be599e1eaac77c4503598dfcf96c8bb
DEPENDS="libwnck3 libdisplay-info libxfce4util"

build() {
	meson_build -Dx11=enabled -Dwayland=disabled -Dintrospection=false \
	    -Dgtk-doc=false -Dvala=disabled
}

install() {
	meson_install
}
