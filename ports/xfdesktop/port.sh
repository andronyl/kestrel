# SPDX-License-Identifier: BSD-2-Clause
# XFCE's desktop: wallpaper, icons and menu.
NAME=xfdesktop
VERSION=4.20.2
URL=https://deb.debian.org/debian/pool/main/x/xfdesktop4/xfdesktop4_4.20.2.orig.tar.bz2
SHA256=1d9bd76015fb6e9aca05e73cd998c7c66ed4fc8c10b626e08fc2eb7c39df3f7b
DEPENDS="garcon exo libxfce4windowing libnotify libyaml"

build() {
	meson_build -Dthunarx=disabled -Dnotifications=enabled -Dwayland=disabled \
	    -Dx11=enabled -Dtests=false
}

install() {
	meson_install
}
