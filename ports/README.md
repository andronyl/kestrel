# Ports

Third-party software for Kestrel, built from upstream source archives with
the cross toolchain in [../toolchain](../toolchain). Each directory here is
one port: a `port.sh`, and sometimes `patches/`.

## Building

    tools/port build NAME...     # NAME and everything it depends on
    make ports                   # the base set: zsh, fastfetch, awk
    make desktop                 # X11, GTK and XFCE (about 90 ports)

A port is rebuilt when it was never built, or when its `port.sh` or patches
changed since. `tools/port build -f NAME` forces it. Builds happen in
`build/ports/NAME`; results go into `build/sysroot` (for building other
ports) and `build/ports-root` (which goes into the system image, without
headers, static libraries and documentation).

## A port

    # SPDX-License-Identifier: BSD-2-Clause
    # One line saying what it is.
    NAME=libfoo
    VERSION=1.2.3
    URL=https://deb.debian.org/debian/pool/main/libf/libfoo/libfoo_1.2.3.orig.tar.xz
    SHA256=...
    DEPENDS="glib zlib"

    build() {
    	meson_build -Ddocs=false
    }

    install() {
    	meson_install
    }

`build` runs in the unpacked source. The helpers, in
[lib.sh](lib.sh):

| | |
|---|---|
| `gnu_configure ARGS`, `gnu_make`, `gnu_install` | autoconf and make; configure is taught the `i686-pc-kestrel` triple and libtool to treat it like Linux |
| `gnu_autoreconf` | for sources shipped without `configure` |
| `meson_build ARGS`, `meson_install` | Meson, with a cross file for Kestrel |
| `cmake_build ARGS`, `cmake_install` | CMake, with `toolchain/kestrel.cmake` |
| `quiet NAME CMD...` | run a command into `NAME.log`, showing its errors only if it fails |

`install` writes into `$sysroot` and `$destdir`; the helpers do both. They
are staging directories: what each port installs is recorded in
`build/ports/manifests`. Other variables a port may set: `EXTRA` (more
archives, one `URL SHA256` per line), `BUILD_ONLY=yes` (needed only to
build other ports: not listed as installed). A port with no `URL` is a
meta port, a name for its `DEPENDS`.

Patches in `patches/*.patch` are applied with `patch -p1`, in name order.
Each begins with a few lines saying why it is needed.

## Porting something new

    tools/port new https://.../foo-1.0.tar.xz

downloads the archive, records its checksum, recognises the build system,
and writes `ports/foo/port.sh` with the dependencies its build files ask
for through pkg-config (from [PROVIDES](PROVIDES), which `tools/port index`
regenerates). Edit it, then `tools/port build foo`. When it fails:

    tools/port diagnose foo

reads the build logs and lists what was missing: functions, headers and
types (and whether libc has them), pkg-config modules (and which port
provides them, or that it is not in `DEPENDS`), configure tests that cannot
run when cross-compiling (answer them in `toolchain/config.site`). Once it
builds:

    tools/port check foo         # libraries or symbols missing at run time
    tools/port files foo         # what it installed
    tools/port sizes             # what each port adds to the image

and try it in the system with `tools/vm`.

Sources come from the Debian archive where it has them (stable URLs, and
the same tarballs as upstream releases), otherwise from upstream.
