# SPDX-License-Identifier: BSD-2-Clause
# GNU make.
NAME=make
VERSION=4.4.1
URL=https://ftp.gnu.org/gnu/make/make-4.4.1.tar.gz
SHA256=dd16fb1d67bfab79a72f5e8390735c49e3e8e70b4945a15ab1f81ddb78658fb3
DEPENDS=""

build() {
	gnu_configure --disable-nls --without-guile
	gnu_make
}

install() {
	gnu_install
}
