# SPDX-License-Identifier: BSD-2-Clause
# GLib, GObject and GIO: the base of GTK and XFCE.
NAME=glib
VERSION=2.88.2
URL=https://deb.debian.org/debian/pool/main/g/glib2.0/glib2.0_2.88.2.orig.tar.xz
SHA256=cf3f215a640c8a4257f14317586b8f1fdd25a10a93cb4bdda147c0f9ad88e74f
DEPENDS="libffi pcre2 zlib"

build() {
	meson_build -Dtests=false -Dnls=disabled -Dlibmount=disabled \
	    -Dselinux=disabled -Dxattr=false -Dintrospection=disabled \
	    -Dman-pages=disabled -Ddocumentation=false -Dsysprof=disabled \
	    -Dlibelf=disabled -Dglib_debug=disabled -Dinstalled_tests=false \
	    -Dc_args='-Wno-error=format-security -Wno-error=format-nonliteral'
}

install() {
	meson_install
}
