# SPDX-License-Identifier: BSD-2-Clause
# OpenGL function pointer management, which GTK links against.
NAME=libepoxy
VERSION=1.5.10
URL=https://deb.debian.org/debian/pool/main/libe/libepoxy/libepoxy_1.5.10.orig.tar.gz
SHA256=a7ced37f4102b745ac86d6a70a9da399cc139ff168ba6b8002b4d8d43c900c15
DEPENDS="libx11"

# Kestrel has no OpenGL.  libepoxy is built for its API, GLX included
# (GTK's X backend is written against it), and at run time finds no GL
# library to load, so GTK draws everything with cairo.
build() {
	meson_build -Dglx=yes -Degl=no -Dx11=true -Dtests=false -Ddocs=false
}

install() {
	meson_install
}
