# SPDX-License-Identifier: BSD-2-Clause
# 2D graphics library.
NAME=cairo
VERSION=1.18.4
URL=https://deb.debian.org/debian/pool/main/c/cairo/cairo_1.18.4.orig.tar.xz
SHA256=445ed8208a6e4823de1226a74ca319d3600e83f6369f99b14265006599c32ccb
DEPENDS="pixman libpng freetype fontconfig glib libxrender libxext"

build() {
	meson_build -Dxlib=enabled -Dxcb=enabled -Dpng=enabled \
	    -Dfreetype=enabled -Dfontconfig=enabled -Dglib=enabled \
	    -Dzlib=enabled -Dtee=enabled -Dquartz=disabled -Dlzo=disabled \
	    -Dspectre=disabled -Dsymbol-lookup=disabled -Dtests=disabled \
	    -Dgtk_doc=false
}

install() {
	meson_install
}
