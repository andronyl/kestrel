# SPDX-License-Identifier: BSD-2-Clause
# A fast JSON library in C.  Used by fastfetch; installed into the sysroot.
NAME=yyjson
VERSION=0.12.0
URL=https://deb.debian.org/debian/pool/main/y/yyjson/yyjson_0.12.0+ds.orig.tar.xz
SHA256=40828f17feddccf475c164d1aa913476656b4263ab9896392106e4517d5b69dc
DEPENDS=""
BUILD_ONLY=yes

build() {
	cmake -S . -B out -G Ninja -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TOOLCHAIN" \
	    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
	    -DBUILD_SHARED_LIBS=OFF -DYYJSON_BUILD_TESTS=OFF > cmake.log 2>&1 ||
	    { tail -20 cmake.log; exit 1; }
	ninja -C out > ninja.log 2>&1 || { grep error ninja.log | head; exit 1; }
}

install() {
	DESTDIR="$sysroot" ninja -C out install > /dev/null
}
