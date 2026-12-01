# SPDX-License-Identifier: BSD-2-Clause
# Foreign function call library, used by GObject.
NAME=libffi
VERSION=3.8.2
URL=https://deb.debian.org/debian/pool/main/libf/libffi/libffi_3.8.2.orig.tar.gz
SHA256=613aa7d9f09d1971d67377389a67f833328d5b2d9d9eed621a328e00e1d37df3
DEPENDS=""

build() {
	gnu_autoreconf
	gnu_configure --disable-docs --disable-multi-os-directory \
	    --disable-exec-static-tramp
	gnu_make
}

install() {
	gnu_install
}
