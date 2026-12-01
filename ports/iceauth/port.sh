# SPDX-License-Identifier: BSD-2-Clause
# The ICE authority file utility, which the session manager uses.
NAME=iceauth
VERSION=1.0.10
URL=https://www.x.org/releases/individual/app/iceauth-1.0.10.tar.xz
SHA256=3deefb7da26af9dc799b5628d929d91c9af68c78575639944db3b955f29aa029
DEPENDS="libice"

build() {
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
