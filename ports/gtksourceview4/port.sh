# SPDX-License-Identifier: BSD-2-Clause
# Source code display with syntax highlighting, for Mousepad.
NAME=gtksourceview4
VERSION=4.8.4
URL=https://deb.debian.org/debian/pool/main/g/gtksourceview4/gtksourceview4_4.8.4.orig.tar.xz
SHA256=7ec9d18fb283d1f84a3a3eff3b7a72b09a10c9c006597b3fbabbb5958420a87d
DEPENDS="fribidi glib gtk3 libxml2"

build() {
	meson_build -Dgir=false -Dvapi=false -Dgtk_doc=false \
	    -Dglade_catalog=false -Dinstall_tests=false
}

install() {
	meson_install
}
