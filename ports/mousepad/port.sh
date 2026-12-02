# SPDX-License-Identifier: BSD-2-Clause
# A text editor for XFCE.
NAME=mousepad
VERSION=0.7.0
URL=https://deb.debian.org/debian/pool/main/m/mousepad/mousepad_0.7.0.orig.tar.xz
SHA256=e86c59feb08126d4cace368432c16b2dee8e519aaca8a9d2b409ae1cdd200802
DEPENDS="glib gtk3 gtksourceview4 libxfce4ui"

build() {
	meson_build -Dgtksourceview4=enabled -Dpolkit=disabled \
	    -Dgspell-plugin=disabled -Dtest-plugin=disabled
}

install() {
	meson_install
}
