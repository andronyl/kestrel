# SPDX-License-Identifier: BSD-2-Clause
# XFCE's file manager.
NAME=thunar
VERSION=4.20.10
URL=https://deb.debian.org/debian/pool/main/t/thunar/thunar_4.20.10.orig.tar.bz2
SHA256=a5a32b51028dc821155e44cdec025fe70398bae193c619ae6ba8b1babf6f49f1
DEPENDS="exo libxfce4ui"

build() {
	gnu_configure --disable-introspection --disable-gtk-doc \
	    --disable-gudev --disable-notifications --disable-exif \
	    --disable-pcre2 --disable-gio-unix
	gnu_make
}

install() {
	gnu_install
}
