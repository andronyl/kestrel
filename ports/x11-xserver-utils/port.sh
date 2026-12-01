# SPDX-License-Identifier: BSD-2-Clause
# X server utilities; we build xsetroot, xrandr, xset and xmodmap.
NAME=x11-xserver-utils
VERSION=7.7+11
URL=https://deb.debian.org/debian/pool/main/x/x11-xserver-utils/x11-xserver-utils_7.7+11.tar.xz
SHA256=2716ef9a4b554e90f4c36d3718789159faeac77096e751a325a2d38daa4f8e16
DEPENDS="libxaw libxrandr libxcursor xbitmaps"
APPS="xsetroot xrandr xset xmodmap xrdb xhost iceauth"

build() {
	for app in $APPS; do
		cd "$src/$app"
		gnu_configure
		gnu_make
	done
}

install() {
	for app in $APPS; do
		cd "$src/$app"
		gnu_install
	done
}
