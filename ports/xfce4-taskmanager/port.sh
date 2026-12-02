# SPDX-License-Identifier: BSD-2-Clause
# A task manager for XFCE.
NAME=xfce4-taskmanager
VERSION=1.5.8
URL=https://deb.debian.org/debian/pool/main/x/xfce4-taskmanager/xfce4-taskmanager_1.5.8.orig.tar.bz2
SHA256=14b9d68b8feb88a642a9885b8549efe7fc9e6c155f638003f2a4a58d9eb2baab
DEPENDS="libxfce4ui libwnck3 xfconf"

build() {
	gnu_configure --disable-nls --enable-wnck3
	gnu_make
}

install() {
	gnu_install
}
