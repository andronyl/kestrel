# SPDX-License-Identifier: BSD-2-Clause
# X transport library: shared source, compiled into its users.
NAME=xtrans
VERSION=1.6.0
URL=https://deb.debian.org/debian/pool/main/x/xtrans/xtrans_1.6.0.orig.tar.gz
SHA256=936b74c60b19c317c3f3cb1b114575032528dbdaf428740483200ea874c2ca0a
DEPENDS=""
BUILD_ONLY=yes

build() {
	gnu_configure
}

install() {
	gnu_install
}
