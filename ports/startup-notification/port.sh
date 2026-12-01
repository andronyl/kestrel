# SPDX-License-Identifier: BSD-2-Clause
# Launch feedback for X applications.
NAME=startup-notification
VERSION=0.12
URL=https://deb.debian.org/debian/pool/main/s/startup-notification/startup-notification_0.12.orig.tar.gz
SHA256=3c391f7e930c583095045cd2d10eb73a64f085c7fde9d260f2652c7cb3cfbe4a
DEPENDS="xcb-util libx11"

build() {
	gnu_configure lf_cv_sane_realloc=yes
	gnu_make
}

install() {
	gnu_install
}
