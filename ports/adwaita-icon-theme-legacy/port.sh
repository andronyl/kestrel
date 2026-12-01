# SPDX-License-Identifier: BSD-2-Clause
# GNOME's full-color icons, which XFCE's launchers and menus use.
NAME=adwaita-icon-theme-legacy
VERSION=46.2
URL=https://deb.debian.org/debian/pool/main/a/adwaita-icon-theme-legacy/adwaita-icon-theme-legacy_46.2.orig.tar.xz
SHA256=548480f58589a54b72d18833b755b15ffbd567e3187249d74e2e1f8f99f22fb4
DEPENDS="adwaita-icon-theme"

build() {
	meson_build
}

install() {
	meson_install
}
