# SPDX-License-Identifier: BSD-2-Clause
# GNOME's icon theme, the icons GTK itself uses.
NAME=adwaita-icon-theme
VERSION=48.1
URL=https://deb.debian.org/debian/pool/main/a/adwaita-icon-theme/adwaita-icon-theme_48.1.orig.tar.xz
SHA256=cbfe9b86ebcd14b03ba838c49829f7e86a7b132873803b90ac10be7d318a6e12
DEPENDS="hicolor-icon-theme"

build() {
	meson_build
}

install() {
	meson_install
}
