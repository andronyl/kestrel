# SPDX-License-Identifier: BSD-2-Clause
# Image loading for GTK.
NAME=gdk-pixbuf
VERSION=2.44.8
URL=https://deb.debian.org/debian/pool/main/g/gdk-pixbuf/gdk-pixbuf_2.44.8+dfsg.orig.tar.xz
SHA256=d8353493a93fb9eddc66946e17e60a38c2e998f26f3822d11078938b9e962bc5
DEPENDS="glib libpng shared-mime-info"

build() {
	meson_build -Dpng=enabled -Djpeg=disabled -Dtiff=disabled \
	    -Dglycin=disabled -Dintrospection=disabled -Ddocumentation=false \
	    -Dman=false -Dtests=false -Dinstalled_tests=false \
	    -Dbuiltin_loaders=png -Dthumbnailer=disabled
}

install() {
	meson_install
}
