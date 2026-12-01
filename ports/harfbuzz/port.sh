# SPDX-License-Identifier: BSD-2-Clause
# Text shaping engine, for Pango.
NAME=harfbuzz
VERSION=12.3.2
URL=https://deb.debian.org/debian/pool/main/h/harfbuzz/harfbuzz_12.3.2.orig.tar.xz
SHA256=6f6db164359a2da5a84ef826615b448b33e6306067ad829d85d5b0bf936f1bb8
DEPENDS="libcxx glib freetype"

build() {
	meson_build -Dglib=enabled -Dfreetype=enabled -Dgobject=disabled \
	    -Dcairo=disabled -Dicu=disabled -Dgraphite2=disabled \
	    -Dtests=disabled -Ddocs=disabled -Dintrospection=disabled \
	    -Dutilities=disabled -Dbenchmark=disabled
}

install() {
	meson_install
}
