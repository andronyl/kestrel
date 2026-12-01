# SPDX-License-Identifier: BSD-2-Clause
# XFCE's session manager, which starts the desktop.
NAME=xfce4-session
VERSION=4.20.4
URL=https://deb.debian.org/debian/pool/main/x/xfce4-session/xfce4-session_4.20.4.orig.tar.bz2
SHA256=805c373378d080754d69dd2f20db95cdc066c89a4f024a41435ca0d66571c402
DEPENDS="libxfce4ui libxfce4windowing iceauth"

build() {
	# configure looks for iceauth on the build machine; it runs on Kestrel.
	gnu_configure --disable-polkit --disable-wayland --enable-x11 \
	    --with-xsession-prefix=/usr ac_cv_path_ICEAUTH=/usr/bin/iceauth
	gnu_make
}

install() {
	gnu_install
}
