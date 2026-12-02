# SPDX-License-Identifier: BSD-2-Clause
# The graphical installer, Kestrel's own (its source is in apps/installer);
# kestrel-install, in the base system, does the work.
NAME=kestrel-installer
VERSION=1.0
SRCDIR=apps/installer
DEPENDS="gtk3"

build() {
	gnu_make
}

install() {
	gnu_install PREFIX=/usr
}
