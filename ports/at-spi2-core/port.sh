# SPDX-License-Identifier: BSD-2-Clause
# The accessibility toolkit (ATK) and its D-Bus bridge, which GTK needs.
NAME=at-spi2-core
VERSION=2.62.2
URL=https://deb.debian.org/debian/pool/main/a/at-spi2-core/at-spi2-core_2.62.2.orig.tar.xz
SHA256=7ce81820ddf873b8d930177e0790f730f60d22d8e0acee9ba8f75d8202598de3
DEPENDS="dbus glib libxi libxtst"

build() {
	meson_build -Dintrospection=disabled -Ddocs=false -Duse_systemd=false \
	    -Dx11=enabled -Ddbus_daemon=/usr/bin/dbus-daemon \
	    -Ddefault_bus=dbus-daemon -Dgtk2_atk_adaptor=false
}

install() {
	meson_install
}
