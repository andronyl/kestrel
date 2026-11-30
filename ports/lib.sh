# SPDX-License-Identifier: BSD-2-Clause
#
# Shared helpers for building third-party software for Kestrel.  A port
# is a directory with a port.sh that sets NAME, VERSION, URL and SHA256
# and defines build() and install(); this file does the rest.
#
# Usage: sh ports/lib.sh ports/<name>

set -eu

top=$(cd "$(dirname "$0")/.." && pwd)
portdir=$(cd "$1" && pwd)
work=$top/build/ports
distfiles=$work/distfiles
destdir=$top/build/ports-root		# installed into the system image
sysroot=$top/build/sysroot		# libraries for building other ports
toolchain=$top/toolchain

export CC="$toolchain/kestrel-cc"
export AR="$toolchain/kestrel-ar"
export RANLIB="$toolchain/kestrel-ranlib"
export CFLAGS="-O2"
export KESTREL_SYSROOT="$sysroot"
CMAKE_TOOLCHAIN="$toolchain/kestrel.cmake"
HOST=i686-pc-kestrel
BUILD=$(uname -m)-pc-linux-gnu

msg() {
	printf '==> %s\n' "$*"
}

# Download the source once, and check it against the recorded hash.
fetch() {
	mkdir -p "$distfiles"
	file=$distfiles/$(basename "$URL")
	if [ ! -f "$file" ]; then
		msg "fetching $URL"
		curl -fsSL --retry 3 -o "$file.part" "$URL"
		mv "$file.part" "$file"
	fi
	echo "$SHA256  $file" | sha256sum -c --quiet - ||
	    { echo "checksum mismatch for $file" >&2; exit 1; }
}

extract() {
	srcroot=$work/$NAME
	rm -rf "$srcroot"
	mkdir -p "$srcroot"
	tar -xf "$file" -C "$srcroot"
	src=$srcroot/$(ls "$srcroot")
	for p in "$portdir"/patches/*.patch; do
		[ -f "$p" ] || continue
		msg "applying $(basename "$p")"
		patch -d "$src" -p1 --quiet < "$p"
	done
}

. "$portdir/port.sh"

msg "building $NAME $VERSION"
fetch
extract
cd "$src"
build
mkdir -p "$destdir"
install
# Record what is installed in the image (fastfetch counts these).  Ports
# that only provide libraries for building others set BUILD_ONLY=yes.
if [ "${BUILD_ONLY:-no}" != yes ]; then
	mkdir -p "$destdir/var/db/ports"
	echo "$VERSION" > "$destdir/var/db/ports/$NAME"
fi
msg "$NAME $VERSION installed"
