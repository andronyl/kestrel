# SPDX-License-Identifier: BSD-2-Clause
# The X server, with a Kestrel display and input driver (Xkestrel).
NAME=xorg-server
VERSION=21.1.26
URL=https://deb.debian.org/debian/pool/main/x/xorg-server/xorg-server_21.1.26.orig.tar.gz
SHA256=023f05307350a3645084353c81bfb62fe9b9afe2b5e885cabc0892ae87de1f31
DEPENDS="pixman libxfont libxkbfile libxau x11-xkb-utils xkeyboard-config
	libxcb"

build() {
	# Xkestrel draws with fb in software; Xvfb is handy for testing.
	meson_build -Dxorg=false -Dxephyr=false -Dxnest=false -Dxwin=false \
	    -Dxquartz=false -Dxvfb=true -Dxkestrel=true -Dglamor=false \
	    -Dglx=false -Ddri1=false -Ddri2=false -Ddri3=false -Ddrm=false \
	    -Dxdmcp=false -Dipv6=false -Dinput_thread=false \
	    -Dlisten_tcp=false -Dlisten_unix=true -Dlisten_local=true \
	    -Dudev=false -Dudev_kms=false -Dhal=false -Dsystemd_logind=false \
	    -Dxselinux=false -Dmitshm=false -Dsha1=libc -Dpciaccess=false \
	    -Dint10=false -Dvgahw=false -Dagp=false -Dlinux_apm=false \
	    -Dlinux_acpi=false -Dsuid_wrapper=false -Ddocs=false \
	    -Dxv=false -Dxvmc=false -Ddga=false -Dlibunwind=false \
	    -Dxcsecurity=false -Dsecure-rpc=false \
	    -Ddefault_font_path=built-ins \
	    -Dxkb_dir=/usr/share/X11/xkb -Dxkb_bin_dir=/usr/bin \
	    -Dxkb_output_dir=/var/lib/xkb -Dlog_dir=/var/log
}

install() {
	meson_install
	# "X" is the server xinit and startx run; compiled keymaps go in
	# /var/lib/xkb.
	ln -sf Xkestrel "$destdir/usr/bin/X"
	mkdir -p "$destdir/var/lib/xkb"
}
