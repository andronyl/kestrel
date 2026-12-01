# SPDX-License-Identifier: BSD-2-Clause
# XFCE's window manager.
NAME=xfwm4
VERSION=4.20.0
URL=https://deb.debian.org/debian/pool/main/x/xfwm4/xfwm4_4.20.0.orig.tar.bz2
SHA256=a58b63e49397aa0d8d1dcf0636be93c8bb5926779aef5165e0852890190dcf06

build() {
	gnu_configure --disable-epoxy --disable-xpresent --enable-startup-notification \
	    --enable-xsync --enable-render --enable-randr --enable-compositor \
	    --disable-poswin
	gnu_make
}

install() {
	gnu_install
}
