# SPDX-License-Identifier: BSD-2-Clause
# The fmt formatting library, for VTE.
NAME=fmt
VERSION=12.2.1
URL=https://deb.debian.org/debian/pool/main/f/fmtlib/fmtlib_12.2.1+ds1.orig.tar.xz
SHA256=12b45e6c01f57963fda6af853067216a6225671b18729ada86ea068844e31365
DEPENDS="libcxx"
BUILD_ONLY=yes		# VTE uses it as headers only

build() {
	cmake_build -DFMT_TEST=OFF -DFMT_DOC=OFF -DBUILD_SHARED_LIBS=OFF
}

install() {
	cmake_install
}
