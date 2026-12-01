# SPDX-License-Identifier: BSD-2-Clause
# YAML parsing, for xfdesktop.
NAME=libyaml
VERSION=0.2.7
URL=https://deb.debian.org/debian/pool/main/liby/libyaml/libyaml_0.2.7.orig.tar.gz
SHA256=7f76964485c67dc4e1537fdfd4ad5c8772bcef501c5451b617e43f831034994e
DEPENDS=""

build() {
	gnu_autoreconf
	gnu_configure
	gnu_make
}

install() {
	gnu_install
}
