# SPDX-License-Identifier: BSD-2-Clause
# Keyboard layout descriptions for XKB.
NAME=xkeyboard-config
VERSION=2.48
URL=https://deb.debian.org/debian/pool/main/x/xkeyboard-config/xkeyboard-config_2.48.orig.tar.xz
SHA256=b77041324f0109f77161ee43743fe04baa485866af8460d31e476ad3f7648fd5
DEPENDS=""

build() {
	meson_build -Dxorg-rules-symlinks=true -Dcompat-rules=true
}

install() {
	meson_install
	# Where the X server and xkbcomp look for it.
	for d in "$sysroot" "$destdir"; do
		mkdir -p "$d/usr/share/X11"
		ln -sfn ../xkeyboard-config-2 "$d/usr/share/X11/xkb"
	done
}
