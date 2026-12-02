# SPDX-License-Identifier: BSD-2-Clause
# Recognise the type of a file by its contents.
NAME=file
VERSION=5.47
URL=https://deb.debian.org/debian/pool/main/f/file/file_5.47.orig.tar.gz
SHA256=45672fec165cb4cc1358a2d76b5d57d22876dcb97ab169427ac385cbe1d5597a
DEPENDS="zlib xz"

# Compiling the magic database runs file itself, and it must be the same
# version: a copy built for the build machine does that.
build() {
	mkdir -p native
	(cd native && quiet native-configure ../configure --disable-shared \
	    --disable-libseccomp --disable-zlib --disable-bzlib \
	    --disable-xzlib --disable-zstdlib --disable-lzlib \
	    CC=cc CFLAGS=-O2 CONFIG_SITE=/dev/null &&
	    quiet native-make make -j"$JOBS")
	gnu_configure --disable-libseccomp --disable-bzlib --disable-zstdlib \
	    --disable-lzlib
	gnu_make FILE_COMPILE="$src/native/src/file"
}

install() {
	gnu_install
}
