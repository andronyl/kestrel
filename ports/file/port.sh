# SPDX-License-Identifier: BSD-2-Clause
# Recognise the type of a file by its contents.
NAME=file
VERSION=5.47
URL=https://deb.debian.org/debian/pool/main/f/file/file_5.47.orig.tar.gz
SHA256=45672fec165cb4cc1358a2d76b5d57d22876dcb97ab169427ac385cbe1d5597a
DEPENDS="zlib xz"

build() {
	gnu_configure --disable-libseccomp --disable-bzlib --disable-zstdlib \
	    --disable-lzlib
	gnu_make
}

install() {
	gnu_install
}
