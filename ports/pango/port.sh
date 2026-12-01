# SPDX-License-Identifier: BSD-2-Clause
# Text layout and rendering.
NAME=pango
VERSION=1.57.1
URL=https://deb.debian.org/debian/pool/main/p/pango1.0/pango1.0_1.57.1.orig.tar.xz
SHA256=e65d6d117080dc3aeeb7d8b4b3b518f7383aa2e6cfce23117c623cd624764c2f
DEPENDS="harfbuzz cairo fribidi fontconfig glib"

build() {
	meson_build -Dintrospection=disabled -Ddocumentation=false \
	    -Dbuild-testsuite=false -Dbuild-examples=false -Dxft=disabled \
	    -Dfreetype=enabled -Dfontconfig=enabled -Dcairo=enabled \
	    -Dlibthai=disabled -Dsysprof=disabled -Dman-pages=false
}

install() {
	meson_install
}
