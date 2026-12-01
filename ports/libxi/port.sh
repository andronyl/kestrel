# SPDX-License-Identifier: BSD-2-Clause
# X Input extension library.
NAME=libxi
VERSION=1.8.2
URL=https://deb.debian.org/debian/pool/main/libx/libxi/libxi_1.8.2.orig.tar.gz
SHA256=5542daec66febfeb6f51d57abfa915826efe2e3af57534f4105b82240ea3188d
DEPENDS="libxext libxfixes"

build() {
	gnu_configure --enable-malloc0returnsnull=no --disable-specs \
	    --without-xmlto --without-fop --disable-docs
	gnu_make
}

install() {
	gnu_install
}
