# SPDX-License-Identifier: BSD-2-Clause
# XFCE's window manager.
NAME=xfwm4
VERSION=4.20.0
URL=https://deb.debian.org/debian/pool/main/x/xfwm4/xfwm4_4.20.0.orig.tar.bz2
SHA256=a58b63e49397aa0d8d1dcf0636be93c8bb5926779aef5165e0852890190dcf06
DEPENDS="libxfce4ui libwnck3"

build() {
	gnu_configure --disable-epoxy --disable-xpresent --enable-startup-notification \
	    --enable-xsync --enable-render --enable-randr --enable-compositor \
	    --disable-poswin
	gnu_make
}

# The compositor is off by default: on a frame buffer drawn by the CPU
# it costs more than it gives, and windows with an alpha channel (as
# xfce4-terminal's) come out blank with it.
install() {
	gnu_install
	for root in "$sysroot" "$destdir"; do
		sed -i 's/^use_compositing=true$/use_compositing=false/' \
		    "$root/usr/share/xfwm4/defaults"
	done
}
