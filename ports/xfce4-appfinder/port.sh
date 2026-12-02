# SPDX-License-Identifier: BSD-2-Clause
# Finds and launches applications, for XFCE.
NAME=xfce4-appfinder
VERSION=4.20.0
URL=https://deb.debian.org/debian/pool/main/x/xfce4-appfinder/xfce4-appfinder_4.20.0.orig.tar.bz2
SHA256=82ca82f77dc83e285db45438c2fe31df445148aa986ffebf2faabee4af9e7304
DEPENDS="garcon libxfce4ui xfconf"

build() {
	gnu_configure --disable-nls
	gnu_make
}

install() {
	gnu_install
}
