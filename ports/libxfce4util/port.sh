# SPDX-License-Identifier: BSD-2-Clause
# XFCE's basic utility library.
NAME=libxfce4util
VERSION=4.20.1
URL=https://deb.debian.org/debian/pool/main/libx/libxfce4util/libxfce4util_4.20.1.orig.tar.bz2
SHA256=84bfc4daab9e466193540c3665eee42b2cf4d24e3f38fc3e8d1e0a2bebe3b8f1
DEPENDS="glib"

build() {
	meson_build -Dintrospection=false -Dvala=disabled -Dgtk-doc=false
}

install() {
	meson_install
}
