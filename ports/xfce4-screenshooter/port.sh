# SPDX-License-Identifier: BSD-2-Clause
# Screenshots, for XFCE.
NAME=xfce4-screenshooter
VERSION=1.11.3
URL=https://deb.debian.org/debian/pool/main/x/xfce4-screenshooter/xfce4-screenshooter_1.11.3.orig.tar.xz
SHA256=1f6a14f7d1b0c440f31e24a8cc4fe2996185357fa786f0c2cdfe564ef673a710
DEPENDS="exo glib gtk3 libx11 libxext libxfce4ui libxfce4util libxfixes libxi xfce4-panel xfconf"

build() {
	meson_build -Dx11=enabled -Dwayland=disabled -Dxfixes=enabled
}

install() {
	meson_install
}
