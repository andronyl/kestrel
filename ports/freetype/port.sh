# SPDX-License-Identifier: BSD-2-Clause
# FreeType font rasteriser.
NAME=freetype
VERSION=2.14.3
URL=https://deb.debian.org/debian/pool/main/f/freetype/freetype_2.14.3+dfsg.orig.tar.xz
SHA256=dc1bec263a6fffa436029efe6428f601d6b1a0b800837508ee3e49bbab8f1006
DEPENDS="zlib libpng"

build() {
	# No HarfBuzz (it is built later, on top of FreeType) or Brotli.
	meson_build -Dharfbuzz=disabled -Dbrotli=disabled -Dbzip2=disabled \
	    -Dpng=enabled -Dzlib=enabled -Dtests=disabled
}

install() {
	meson_install
}
