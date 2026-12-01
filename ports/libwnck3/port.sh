# SPDX-License-Identifier: BSD-2-Clause
# The window navigator library, for the panel's window list.
NAME=libwnck3
VERSION=43.3
URL=https://deb.debian.org/debian/pool/main/libw/libwnck3/libwnck3_43.3.orig.tar.xz
SHA256=6af8ac41a8f067ade1d3caaed254a83423b5f61ad3f7a460fcacbac2e192bdf7
DEPENDS="gtk3 startup-notification libxres"

build() {
	meson_build -Dintrospection=disabled -Dgtk_doc=false \
	    -Dstartup_notification=enabled -Dinstall_tools=false
}

install() {
	meson_install
}
