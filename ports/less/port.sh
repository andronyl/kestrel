# SPDX-License-Identifier: BSD-2-Clause
# A pager.
NAME=less
VERSION=668
URL=https://deb.debian.org/debian/pool/main/l/less/less_710+really668.orig.tar.gz
SHA256=2819f55564d86d542abbecafd82ff61e819a3eec967faa36cd3e68f1596a44b8
DEPENDS=""

build() {
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
