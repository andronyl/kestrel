# SPDX-License-Identifier: BSD-2-Clause
# Small X applications; we build xclock and xeyes.
NAME=x11-apps
VERSION=7.7+11
URL=https://deb.debian.org/debian/pool/main/x/x11-apps/x11-apps_7.7+11.tar.gz
SHA256=9f3c09e4f60caa459e0401d50cced714f10d4fb8b792c6fb906186b933520058
DEPENDS="libxaw libxrender libxi libxext libxfixes libxkbfile libxmu"
APPS="xeyes xclock xlogo xwd xwud"

build() {
	for app in $APPS; do
		cd "$src/$app"
		gnu_configure --without-xft
		gnu_make
	done
}

install() {
	for app in $APPS; do
		cd "$src/$app"
		gnu_install
	done
}
