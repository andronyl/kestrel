# SPDX-License-Identifier: BSD-2-Clause
# Utility libraries for XCB, for startup-notification.
NAME=xcb-util
VERSION=0.4.1
URL=https://deb.debian.org/debian/pool/main/x/xcb-util/xcb-util_0.4.1.orig.tar.gz
SHA256=21c6e720162858f15fe686cef833cf96a3e2a79875f84007d76f6d00417f593a
DEPENDS="libxcb"

build() {
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
