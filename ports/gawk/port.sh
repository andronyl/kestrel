# SPDX-License-Identifier: BSD-2-Clause
# GNU awk.
NAME=gawk
VERSION=5.3.2
URL=https://ftp.gnu.org/gnu/gawk/gawk-5.3.2.tar.xz
SHA256=f8c3486509de705192138b00ef2c00bbbdd0e84c30d5c07d23fc73a9dc4cc9cc
DEPENDS=""

build() {
	gnu_configure --disable-nls --disable-extensions
	gnu_make
}

install() {
	gnu_install
}
