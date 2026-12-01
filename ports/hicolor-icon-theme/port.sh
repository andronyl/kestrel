# SPDX-License-Identifier: BSD-2-Clause
# The fallback icon theme.
NAME=hicolor-icon-theme
VERSION=0.18
URL=https://deb.debian.org/debian/pool/main/h/hicolor-icon-theme/hicolor-icon-theme_0.18.orig.tar.xz
SHA256=db0e50a80aa3bf64bb45cbca5cf9f75efd9348cf2ac690b907435238c3cf81d7
DEPENDS=""

build() {
	meson_build
}

install() {
	meson_install
}
