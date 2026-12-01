# SPDX-License-Identifier: BSD-2-Clause
# Perl-compatible regular expressions, used by GLib.
NAME=pcre2
VERSION=10.46
URL=https://deb.debian.org/debian/pool/main/p/pcre2/pcre2_10.46.orig.tar.gz
SHA256=8d28d7f2c3b970c3a4bf3776bcbb5adfc923183ce74bc8df1ebaad8c1985bd07
DEPENDS=""

build() {
	gnu_configure --disable-jit --enable-pcre2-16=no --enable-pcre2-32=no
	gnu_make
}

install() {
	gnu_install
}
