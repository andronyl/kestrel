# SPDX-License-Identifier: BSD-2-Clause
# JPEG images.
NAME=libjpeg-turbo
VERSION=3.1.3
URL=https://deb.debian.org/debian/pool/main/libj/libjpeg-turbo/libjpeg-turbo_3.1.3.orig.tar.gz
SHA256=3a13a5ba767dc8264bc40b185e41368a80d5d5f945944d1dbaa4b2fb0099f4e5
DEPENDS=""

build() {
	cmake_build -DENABLE_STATIC=OFF -DWITH_SIMD=OFF -DWITH_TURBOJPEG=OFF
}

install() {
	cmake_install
}
