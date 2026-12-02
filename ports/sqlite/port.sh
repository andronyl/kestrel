# SPDX-License-Identifier: BSD-2-Clause
# SQLite, the embedded SQL database.
NAME=sqlite
VERSION=3.54.1
URL=https://deb.debian.org/debian/pool/main/s/sqlite3/sqlite3_3.54.1.orig.tar.xz
SHA256=faeff7682200b3dd58c8f0f229892a7271c73c1fdabc86e7315eb31eb7cb6e83
DEPENDS=""

build() {
	gnu_configure --disable-static --disable-readline
	gnu_make
}

install() {
	gnu_install
}
