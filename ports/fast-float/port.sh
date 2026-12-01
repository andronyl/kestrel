# SPDX-License-Identifier: BSD-2-Clause
# Number parsing (headers only), for VTE.
NAME=fast-float
VERSION=8.1.0
URL=https://deb.debian.org/debian/pool/main/f/fast-float/fast-float_8.1.0.orig.tar.gz
SHA256=4bfabb5979716995090ce68dce83f88f99629bc17ae280eae79311c5340143e1
DEPENDS="libcxx"
BUILD_ONLY=yes		# headers only

build() {
	cmake_build -DFASTFLOAT_TEST=OFF
}

install() {
	cmake_install
}
