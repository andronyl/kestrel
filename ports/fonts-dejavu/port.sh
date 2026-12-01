# SPDX-License-Identifier: BSD-2-Clause
# The DejaVu fonts, the desktop's default.
NAME=fonts-dejavu
VERSION=2.37
URL=https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2
SHA256=fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7
DEPENDS="fontconfig"

# Only the faces the desktop uses: the image lives in memory.
FACES="DejaVuSans DejaVuSans-Bold DejaVuSans-Oblique DejaVuSans-BoldOblique
	DejaVuSansMono DejaVuSansMono-Bold DejaVuSerif DejaVuSerif-Bold"

build() {
	:
}

install() {
	for root in "$sysroot" "$destdir"; do
		mkdir -p "$root/usr/share/fonts/dejavu" \
		    "$root/usr/share/fontconfig/conf.avail" \
		    "$root/etc/fonts/conf.d"
		for face in $FACES; do
			cp "ttf/$face.ttf" "$root/usr/share/fonts/dejavu/"
		done
		for conf in 57-dejavu-sans.conf 57-dejavu-sans-mono.conf \
		    57-dejavu-serif.conf; do
			cp "fontconfig/$conf" "$root/usr/share/fontconfig/conf.avail/"
			ln -sf "/usr/share/fontconfig/conf.avail/$conf" \
			    "$root/etc/fonts/conf.d/$conf"
		done
	done
}
