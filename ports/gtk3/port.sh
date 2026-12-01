# SPDX-License-Identifier: BSD-2-Clause
# The GTK 3 toolkit, which XFCE is written with.
NAME=gtk3
VERSION=3.24.52
URL=https://deb.debian.org/debian/pool/main/g/gtk+3.0/gtk+3.0_3.24.52.orig.tar.xz
SHA256=80931fa472a77b9a164f6740e3c0b444fac6770054632d35a7ff9d679e5e7b9f
DEPENDS="pango cairo gdk-pixbuf at-spi2-core libepoxy libxi libxrandr
	libxcursor libxdamage libxcomposite libxinerama librsvg
	shared-mime-info adwaita-icon-theme-legacy fonts-dejavu"

build() {
	meson_build -Dx11_backend=true -Dwayland_backend=false \
	    -Dbroadway_backend=false -Dxinerama=yes -Dprint_backends=file \
	    -Dcolord=no -Dintrospection=false -Ddemos=false -Dexamples=false \
	    -Dtests=false -Dgtk_doc=false -Dman=false -Dbuiltin_immodules=all
}

install() {
	meson_install
}
