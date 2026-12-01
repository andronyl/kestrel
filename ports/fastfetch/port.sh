# SPDX-License-Identifier: BSD-2-Clause
# A system information tool.  The patch adds a Kestrel platform (detection
# code for what Kestrel has, "not supported" for what it lacks) and a logo.
# Needs the yyjson port in the sysroot first.
NAME=fastfetch
VERSION=2.71.0
URL=https://deb.debian.org/debian/pool/main/f/fastfetch/fastfetch_2.71.0+dfsg.orig.tar.xz
SHA256=d26ab3a63c54c0e3cafc0e157513180a3ab307b2e7f10fdf4b3446c64cd69406
DEPENDS="yyjson"

build() {
	cmake -S . -B out -G Ninja -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TOOLCHAIN" \
	    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
	    -DENABLE_SYSTEM_YYJSON=ON -DENABLE_THREADS=OFF -DENABLE_LTO=OFF \
	    -DBUILD_FLASHFETCH=OFF -DENABLE_IMAGE_LOGO=OFF -DENABLE_ZLIB=OFF \
	    -DENABLE_LUA=OFF -DENABLE_LIBZFS=OFF -DENABLE_WORDEXP=OFF \
	    -DENABLE_WCWIDTH=OFF -DINSTALL_LICENSE=OFF -DSET_TWEAK=OFF \
	    > cmake.log 2>&1 || { tail -20 cmake.log; exit 1; }
	ninja -C out fastfetch > ninja.log 2>&1 ||
	    { grep -E 'error|undefined' ninja.log | head -30; exit 1; }
}

install() {
	mkdir -p "$destdir/bin"
	cp out/fastfetch "$destdir/bin/fastfetch"
}
