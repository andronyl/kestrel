# SPDX-License-Identifier: BSD-2-Clause
# The X protocol C binding.
NAME=libxcb
VERSION=1.17.0
URL=https://deb.debian.org/debian/pool/main/libx/libxcb/libxcb_1.17.0.orig.tar.gz
SHA256=2c69287424c9e2128cb47ffe92171e10417041ec2963bceafb65cb3fcf8f0b85
DEPENDS="xcb-proto libxau"

build() {
	gnu_configure --without-doxygen --disable-devel-docs
	# The protocol descriptions and their generator are in the sysroot.
	py=$(echo "$sysroot"/usr/lib/python3*/site-packages)
	gnu_make XCBPROTO_XCBINCLUDEDIR="$sysroot/usr/share/xcb" \
	    XCBPROTO_XCBPYTHONDIR="$py"
}

install() {
	gnu_install
}
