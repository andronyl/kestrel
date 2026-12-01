# SPDX-License-Identifier: BSD-2-Clause
# LZ4 compression, which VTE keeps its scrollback in.
NAME=lz4
VERSION=1.11.1
URL=https://deb.debian.org/debian/pool/main/l/lz4/lz4_1.11.1.orig.tar.gz
SHA256=683fed08a844ad012196381e40badf80c0bbe4962959761416d41c9e67d77ec7
DEPENDS=""

# The library only.  Its Makefile names shared libraries by the system it
# is told it is on; Kestrel's are named as Linux's.
build() {
	gnu_make -C lib TARGET_OS=Linux PREFIX=/usr
}

install() {
	gnu_install -C lib TARGET_OS=Linux PREFIX=/usr
}
