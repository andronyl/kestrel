# SPDX-License-Identifier: BSD-2-Clause
# XFCE's terminal emulator.
NAME=xfce4-terminal
VERSION=1.2.0
URL=https://deb.debian.org/debian/pool/main/x/xfce4-terminal/xfce4-terminal_1.2.0.orig.tar.xz
SHA256=6874c7b975cc3dc3bd636d57ffec723de7458202defe65377593d3a7e0734b94
DEPENDS="vte libxfce4ui"

build() {
	meson_build -Dx11=enabled -Dwayland=disabled -Dgtk-layer-shell=disabled \
	    -Dlibutempter=disabled -Ddoc=false
}

install() {
	meson_install
}
