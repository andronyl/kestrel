# SPDX-License-Identifier: BSD-2-Clause
# Compression library.
NAME=zlib
VERSION=1.3.1
URL=https://deb.debian.org/debian/pool/main/z/zlib/zlib_1.3.dfsg+really1.3.1.orig.tar.gz
SHA256=60dd315c07f616887caa029408308a018ace66e3d142726a97db164b3b8f69fb
DEPENDS=""

build() {
	# zlib's own configure script, not autoconf.
	CHOST=$HOST LDSHARED="$CC -shared -Wl,-soname,libz.so.1" \
	    quiet configure ./configure --prefix=/usr --shared
	gnu_make
}

install() {
	gnu_install
}
