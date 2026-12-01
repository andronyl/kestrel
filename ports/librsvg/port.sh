# SPDX-License-Identifier: BSD-2-Clause
# SVG rendering, and the image loader that lets GTK draw SVG icons.  This is
# the last release written in C (later ones are Rust).
NAME=librsvg
VERSION=2.40.21
URL=https://download.gnome.org/sources/librsvg/2.40/librsvg-2.40.21.tar.xz
SHA256=f7628905f1cada84e87e2b14883ed57d8094dca3281d5bcb24ece4279e9a92ba
DEPENDS="libcroco gdk-pixbuf cairo pango libxml2"

build() {
	gnu_configure --disable-introspection --disable-vala \
	    --disable-tools --enable-pixbuf-loader \
	    GDK_PIXBUF_QUERYLOADERS=/bin/true
	# pkg-config prefixes the sysroot to the loader directory: make it
	# the path on Kestrel.
	gnu_make gdk_pixbuf_moduledir=/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders
}

install() {
	gnu_install gdk_pixbuf_moduledir=/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders
}
