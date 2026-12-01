# SPDX-License-Identifier: BSD-2-Clause
# The freedesktop.org file type database.
NAME=shared-mime-info
VERSION=2.4
URL=https://deb.debian.org/debian/pool/main/s/shared-mime-info/shared-mime-info_2.4.orig.tar.bz2
SHA256=32dc32ae39ff1c1bf8434dd3b36770b48538a1772bc0298509d034f057005992
DEPENDS="glib libxml2 libcxx"

build() {
	meson_build -Dupdate-mimedb=false -Dbuild-translations=false \
	    -Dbuild-tests=false
}

# The database is compiled with the build machine's update-mime-database:
# mime.cache is the same on every architecture.
install() {
	meson_install
	for root in "$sysroot" "$destdir"; do
		quiet update-mime-database update-mime-database \
		    "$root/usr/share/mime"
	done
}
