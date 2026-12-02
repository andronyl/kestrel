# SPDX-License-Identifier: BSD-2-Clause
#
# Shared helpers for building third-party software for Kestrel.  A port
# is a directory with a port.sh that sets NAME, VERSION, URL and SHA256
# and defines build() and install(); this file does the rest.  A port
# made of several archives lists the others in EXTRA, one "URL SHA256"
# per line; they are unpacked next to the first.
#
# Libraries are installed twice: into the sysroot, so that later ports
# can build against them, and into the system image.  The image leaves
# out headers, static libraries and other development files.
#
# Usage: sh ports/lib.sh ports/<name>, which builds one port, or
# tools/port, which also builds what it depends on (DEPENDS).

set -eu

top=$(cd "$(dirname "$0")/.." && pwd)
portdir=$(cd "$1" && pwd)
work=$top/build/ports
distfiles=$work/distfiles
destdir=$top/build/ports-root		# installed into the system image
sysroot=$top/build/sysroot		# libraries for building other ports
toolchain=$top/toolchain

export CC="$toolchain/kestrel-cc"
export CXX="$toolchain/kestrel-c++"
export AR="$toolchain/kestrel-ar"
export RANLIB="$toolchain/kestrel-ranlib"
export STRIP=llvm-strip
export CFLAGS="-O2"
export CXXFLAGS="-O2"
export KESTREL_SYSROOT="$sysroot"
export CONFIG_SITE="$toolchain/config.site"

# pkg-config looks only in the sysroot, and prefixes the paths it prints.
export PKG_CONFIG=pkg-config
export PKG_CONFIG_PATH=
export PKG_CONFIG_LIBDIR="$sysroot/usr/lib/pkgconfig:$sysroot/usr/share/pkgconfig"
export PKG_CONFIG_SYSROOT_DIR="$sysroot"

CMAKE_TOOLCHAIN="$toolchain/kestrel.cmake"
HOST=i686-pc-kestrel
BUILD=$(uname -m)-pc-linux-gnu
JOBS=$(nproc)

msg() {
	printf '==> %s\n' "$*"
}

# Download a source archive once, and check it against the recorded hash.
fetch_one() {
	mkdir -p "$distfiles"
	file=$distfiles/$(basename "$1")
	if [ ! -f "$file" ]; then
		msg "fetching $1"
		curl -fsSL --retry 3 -o "$file.part" "$1"
		mv "$file.part" "$file"
	fi
	echo "$2  $file" | sha256sum -c --quiet - ||
	    { echo "checksum mismatch for $file" >&2; exit 1; }
}

fetch() {
	printf '%s\n' "${EXTRA:-}" | while read -r url sum; do
		if [ -n "$url" ]; then fetch_one "$url" "$sum"; fi
	done
	fetch_one "$URL" "$SHA256"
}

extract() {
	srcroot=$work/$NAME
	rm -rf "$srcroot"
	mkdir -p "$srcroot"
	tar -xf "$file" -C "$srcroot"
	src=$srcroot/$(tar -tf "$file" | head -1 | cut -d/ -f1)
	printf '%s\n' "${EXTRA:-}" | while read -r url sum; do
		if [ -n "$url" ]; then
			tar -xf "$distfiles/$(basename "$url")" -C "$srcroot"
		fi
	done
	for p in "$portdir"/patches/*.patch; do
		[ -f "$p" ] || continue
		msg "applying $(basename "$p")"
		patch -d "$src" -p1 --quiet < "$p"
	done
}

# Run a command quietly, showing the end of its log if it fails.
quiet() {
	log=$src/$1.log
	shift
	"$@" > "$log" 2>&1 || {
		grep -E 'error|Error|ERROR' "$log" | head -30
		tail -15 "$log"
		exit 1
	}
}

# Teach a GNU build system about Kestrel.  config.sub learns the triple;
# libtool, which knows nothing of Kestrel, is told to treat it like
# Linux: ELF shared libraries, lib<name>.so.<version>, -fPIC.
gnu_prepare() {
	find . -name config.sub | while read -r f; do
		[ -f "$f.orig" ] && continue
		mv "$f" "$f.orig"
		cp "$toolchain/config.sub" "$f"
	done
	# gnulib, in most GNU packages, finds a locale's name the way musl
	# offers it only on Linux; Kestrel's libc offers it the same way.
	grep -rl --include='*.c' 'defined __linux__ && HAVE_LANGINFO_H && defined NL_LOCALE_NAME' . 2>/dev/null |
	    while read -r f; do
		sed -i 's/defined __linux__ && HAVE_LANGINFO_H && defined NL_LOCALE_NAME/(defined __linux__ || defined __kestrel__) \&\& HAVE_LANGINFO_H \&\& defined NL_LOCALE_NAME/' "$f"
	done
	# Keep the timestamps, or make would want to rerun autoconf.
	find . -name configure | while read -r f; do
		cp -p "$f" "$f.stamp"
		sed -i 's/\(^\|[ (|]\)linux\*\([ |)]\)/\1linux* | kestrel*\2/g' "$f"
		touch -r "$f.stamp" "$f"
		rm "$f.stamp"
	done
}

# For sources shipped without a generated configure script.
gnu_autoreconf() {
	quiet autoreconf autoreconf -fi
}

# ./configure for Kestrel, building shared libraries.
gnu_configure() {
	gnu_prepare
	quiet configure ./configure --host=$HOST --build=$BUILD --prefix=/usr \
	    --sysconfdir=/etc --localstatedir=/var --disable-static \
	    --enable-shared "$@"
}

gnu_make() {
	quiet make make -j"$JOBS" "$@"
}

# Install into the sysroot and the image.
gnu_install() {
	quiet install-sysroot make DESTDIR="$sysroot" install "$@"
	quiet install-image make DESTDIR="$destdir" install "$@"
	tidy
}

# CMake, with the Kestrel toolchain file.
cmake_build() {
	quiet cmake-setup cmake -S "${CMAKE_SRC:-.}" -B out -G Ninja \
	    -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TOOLCHAIN" \
	    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
	    -DCMAKE_INSTALL_LIBDIR=lib "$@"
	quiet ninja ninja -C out -j"$JOBS"
}

cmake_install() {
	quiet install-sysroot env DESTDIR="$sysroot" ninja -C out install
	quiet install-image env DESTDIR="$destdir" ninja -C out install
	tidy
}

# Meson, with a cross file describing Kestrel.
meson_build() {
	cat > "$work/kestrel-cross.ini" <<EOT
[binaries]
c = '$CC'
cpp = '$CXX'
ar = '$AR'
strip = 'llvm-strip'
pkg-config = 'pkg-config'

[properties]
sys_root = '$sysroot'
pkg_config_libdir = '$PKG_CONFIG_LIBDIR'
needs_exe_wrapper = true

[host_machine]
system = 'kestrel'
cpu_family = 'x86'
cpu = 'i686'
endian = 'little'
EOT
	quiet meson-setup meson setup out --cross-file "$work/kestrel-cross.ini" \
	    --prefix=/usr --libdir=lib --sysconfdir=/etc --localstatedir=/var \
	    --buildtype=release -Ddefault_library=shared --wrap-mode=nodownload \
	    "$@"
	quiet ninja ninja -C out -j"$JOBS"
}

meson_install() {
	quiet install-sysroot env DESTDIR="$sysroot" meson install -C out \
	    --no-rebuild
	quiet install-image env DESTDIR="$destdir" meson install -C out \
	    --no-rebuild
	tidy
}

# libtool archives name absolute host paths: drop them.  Strip what goes
# into the image.
tidy() {
	find "$sysroot" "$destdir" -name '*.la' -delete
	find "$destdir" -type f \( -name '*.so*' -o -perm -u+x \) |
	    while read -r f; do
		case $(head -c 4 "$f" | od -An -c | tr -d ' ') in
		177ELF) llvm-strip --strip-unneeded "$f" 2>/dev/null || true ;;
		esac
	done
}

# Build tools that ports install, and that later builds run (found
# through pkg-config, under the sysroot): the sysroot gets the build
# machine's copies in place of Kestrel's, which only run on Kestrel.
HOST_TOOLS="glib-compile-resources glib-compile-schemas glib-mkenums
	glib-genmarshal gdbus-codegen gtk-update-icon-cache
	gtk-encode-symbolic-svg wayland-scanner"

host_tools() {
	for t in $HOST_TOOLS; do
		if [ -e "$sysroot/usr/bin/$t" ] && command -v "$t" >/dev/null
		then
			ln -sf "$(command -v "$t")" "$sysroot/usr/bin/$t"
		fi
	done
}

# Data caches whose format is the same on every machine are built here,
# with the build machine's tools: GSettings schemas, MIME types and icon
# theme caches.
refresh_caches() {
	for root in "$sysroot" "$destdir"; do
		d=$root/usr/share/glib-2.0/schemas
		if [ -d "$d" ]; then
			quiet compile-schemas glib-compile-schemas "$d"
		fi
		for theme in "$root"/usr/share/icons/*/; do
			if [ -f "$theme/index.theme" ]; then
				quiet icon-cache gtk-update-icon-cache -qf "$theme"
			fi
		done
	done
}

. "$portdir/port.sh"

# Install into empty staging trees first, so that what each port
# installs is known exactly: build/ports/manifests/NAME.{sysroot,image}
# list it.  Files an earlier build of the port installed and this one no
# longer does are removed.
install_staged() {
	real_sysroot=$sysroot real_destdir=$destdir
	stage=$work/stage/$NAME
	rm -rf "$stage"
	mkdir -p "$stage/sysroot" "$stage/image"
	sysroot=$stage/sysroot destdir=$stage/image
	install
	sysroot=$real_sysroot destdir=$real_destdir

	manifests=$work/manifests
	mkdir -p "$manifests" "$sysroot" "$destdir"
	for tree in sysroot image; do
		case $tree in
		sysroot) root=$sysroot ;;
		image) root=$destdir ;;
		esac
		new=$manifests/$NAME.$tree
		(cd "$stage/$tree" && find . ! -type d | sort) > "$new.new"
		if [ -f "$new" ]; then
			comm -23 "$new" "$new.new" | while read -r f; do
				rm -f "$root/$f"
			done
		fi
		mv "$new.new" "$new"
		(cd "$stage/$tree" && tar -cf - .) | tar -C "$root" -xf -
	done
	rm -rf "$stage"
}

# Kestrel's own programs that need ports to build (the installer, say)
# keep their source in this tree: SRCDIR names it, relative to the top.
local_source() {
	srcroot=$work/$NAME
	src=$srcroot/$NAME-$VERSION
	rm -rf "$srcroot"
	mkdir -p "$srcroot"
	cp -R "$top/$SRCDIR" "$src"
}

# A port with neither URL nor SRCDIR is a meta port: a name for others.
if [ -z "${URL:-}" ] && [ -z "${SRCDIR:-}" ]; then
	msg "$NAME: $(echo $DEPENDS)"
	exit 0
fi

msg "building $NAME $VERSION"
if [ -n "${SRCDIR:-}" ]; then
	local_source
else
	fetch
	extract
fi
cd "$src"
build
install_staged
host_tools
refresh_caches
# Record what is installed in the image (fastfetch counts these).  Ports
# that only provide files for building others set BUILD_ONLY=yes.
if [ "${BUILD_ONLY:-no}" != yes ]; then
	mkdir -p "$destdir/var/db/ports"
	echo "$VERSION" > "$destdir/var/db/ports/$NAME"
fi
mkdir -p "$work/stamps"
echo "$VERSION" > "$work/stamps/$NAME"
msg "$NAME $VERSION installed"
