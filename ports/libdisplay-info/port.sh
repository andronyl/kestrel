# SPDX-License-Identifier: BSD-2-Clause
# EDID parsing, for libxfce4windowing.
NAME=libdisplay-info
VERSION=0.4.0
URL=https://deb.debian.org/debian/pool/main/libd/libdisplay-info/libdisplay-info_0.4.0.orig.tar.bz2
SHA256=5b88699ca21dceb10ab8fb1b41d1cbd9eabeb3b775e11e86ce9d7d6a3158a318
DEPENDS=""

# The table of monitor makers comes from hwdata, which is only needed
# while building.
EXTRA="https://deb.debian.org/debian/pool/main/h/hwdata/hwdata_0.413.orig.tar.gz 772e07c9a2f889e7c6e244a788444c93f02256839bf3d1966e81383fffcebbaa"

build() {
	sed -i "s|'/usr/share/hwdata/pnp.ids'|'$srcroot/vcrhonek-hwdata-1208336/pnp.ids'|" \
	    meson.build
	meson_build
}

install() {
	meson_install
}
