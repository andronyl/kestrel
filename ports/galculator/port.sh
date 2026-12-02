# SPDX-License-Identifier: BSD-2-Clause
# A scientific calculator.
NAME=galculator
VERSION=2.1.4
URL=https://deb.debian.org/debian/pool/main/g/galculator/galculator_2.1.4.orig.tar.gz
SHA256=dcbdb48ddf8a3f68b9aa5902f880f174fd269de2b7410988148d05871012e142
DEPENDS="gtk3"

build() {
	gnu_autoreconf
	gnu_configure --disable-nls
	gnu_make
}

install() {
	# TODO
}
