# SPDX-License-Identifier: BSD-2-Clause
# The D-Bus message bus, which XFCE's parts talk over.
NAME=dbus
VERSION=1.16.4
URL=https://deb.debian.org/debian/pool/main/d/dbus/dbus_1.16.4.orig.tar.xz
SHA256=d08b05526c2cb7966a5fb79210d6112b1aca3d135f315c1b302e14b4b0297dac
DEPENDS="expat libx11"

build() {
	meson_build -Dapparmor=disabled -Dselinux=disabled -Dlibaudit=disabled \
	    -Dsystemd=disabled -Dlaunchd=disabled -Depoll=disabled \
	    -Dinotify=disabled -Dkqueue=disabled -Dx11_autolaunch=disabled \
	    -Dmodular_tests=disabled -Dinstalled_tests=false \
	    -Ddoxygen_docs=disabled -Dducktype_docs=disabled \
	    -Dxml_docs=disabled -Dqt_help=disabled -Dvalgrind=disabled \
	    -Duser_session=false -Ddbus_user=messagebus \
	    -Druntime_dir=/run -Dsession_socket_dir=/tmp \
	    -Dsystem_socket=/run/dbus/system_bus_socket
}

install() {
	meson_install
}
