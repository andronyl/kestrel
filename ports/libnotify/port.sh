# SPDX-License-Identifier: BSD-2-Clause
# Desktop notifications.
NAME=libnotify
VERSION=0.8.9
URL=https://deb.debian.org/debian/pool/main/libn/libnotify/libnotify_0.8.9.orig.tar.xz
SHA256=c906bb084027ea512f94a60fbfc0cc8d4f17e4b4d525bed370d07a6d8714c923
DEPENDS="gtk3"

build() {
	meson_build -Dintrospection=disabled -Dgtk_doc=false -Ddocbook_docs=disabled \
	    -Dman=false -Dtests=false
}

install() {
	meson_install
}
