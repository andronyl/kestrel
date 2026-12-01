# SPDX-License-Identifier: BSD-2-Clause
# The Tab window manager: a small window manager for testing X.
NAME=twm
VERSION=1.0.10
URL=https://deb.debian.org/debian/pool/main/t/twm/twm_1.0.10.orig.tar.gz
SHA256=679a1d07078c918fa32454498dc15573b299bbb0f001499e213c408e4b2170f5
DEPENDS="libxmu"

build() {
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
