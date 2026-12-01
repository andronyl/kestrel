# SPDX-License-Identifier: BSD-2-Clause
# XKB utilities; we build xkbcomp, which the X server runs to compile keymaps.
NAME=x11-xkb-utils
VERSION=7.7+9
URL=https://deb.debian.org/debian/pool/main/x/x11-xkb-utils/x11-xkb-utils_7.7+9.tar.xz
SHA256=27ae7efb512f3b816c66b7c7290f28de4ae811972e06c5e27a9124d2eab766d4
DEPENDS="libxkbfile libxaw"

build() {
	cd "$src/xkbcomp"
	gnu_configure
	gnu_make
}

install() {
	cd "$src/xkbcomp"
	gnu_install
}
