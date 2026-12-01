# SPDX-License-Identifier: BSD-2-Clause
# Unicode transcoding, for VTE.
NAME=simdutf
VERSION=9.5.0
URL=https://deb.debian.org/debian/pool/main/s/simdutf/simdutf_9.5.0.orig.tar.xz
SHA256=3df5fafe908313f011b5b98c3f08ca9206fd919dfb3fbaec37dcda31c3a47385
DEPENDS="libcxx"

build() {
	cmake_build -DBUILD_SHARED_LIBS=ON -DSIMDUTF_TESTS=OFF \
	    -DSIMDUTF_BENCHMARKS=OFF -DSIMDUTF_TOOLS=OFF -DSIMDUTF_ICONV=OFF
}

install() {
	cmake_install
}
