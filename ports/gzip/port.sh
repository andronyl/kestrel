# SPDX-License-Identifier: BSD-2-Clause
# gzip compression.
NAME=gzip
VERSION=1.14
URL=https://deb.debian.org/debian/pool/main/g/gzip/gzip_1.14.orig.tar.xz
SHA256=01a7b881bd220bfdf615f97b8718f80bdfd3f6add385b993dcf6efd14e8c0ac6
DEPENDS=""

build() {
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
