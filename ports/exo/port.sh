# SPDX-License-Identifier: BSD-2-Clause
# XFCE's application library.
NAME=exo
VERSION=4.20.0
URL=https://deb.debian.org/debian/pool/main/e/exo/exo_4.20.0.orig.tar.bz2
SHA256=4277f799245f1efde01cd917fd538ba6b12cf91c9f8a73fe2035fd5456ec078d
DEPENDS="libxfce4ui"

build() {
	gnu_configure --disable-gtk-doc
	gnu_make
}

install() {
	gnu_install
}
