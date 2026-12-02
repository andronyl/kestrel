# SPDX-License-Identifier: BSD-2-Clause
# An image viewer for XFCE.
NAME=ristretto
VERSION=0.14.0
URL=https://deb.debian.org/debian/pool/main/r/ristretto/ristretto_0.14.0.orig.tar.xz
SHA256=502cf1577de14b38132dc89e56884c5e10f86f6a028d8dde379a8839110fda55
DEPENDS="cairo exo glib gtk3 libexif libx11 libxfce4ui libxfce4util xfconf"

build() {
	meson_build
}

install() {
	meson_install
}
