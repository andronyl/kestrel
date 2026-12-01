# SPDX-License-Identifier: BSD-2-Clause
# CSS parsing, for librsvg.
NAME=libcroco
VERSION=0.6.13
URL=https://download.gnome.org/sources/libcroco/0.6/libcroco-0.6.13.tar.xz
SHA256=767ec234ae7aa684695b3a735548224888132e063f92db585759b422570621d4
DEPENDS="glib libxml2"

build() {
	gnu_configure --disable-gtk-doc
	gnu_make
}

install() {
	gnu_install
}
