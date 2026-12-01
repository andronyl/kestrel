# SPDX-License-Identifier: BSD-2-Clause
# The One True Awk (Aho, Weinberger, Kernighan), the POSIX awk.
NAME=awk
VERSION=20220912
URL=https://deb.debian.org/debian/pool/main/o/original-awk/original-awk_2022-09-12.orig.tar.gz
SHA256=25e0846d5a4a20e90304bee282b068f65966406178a1e737fa0ac6744aef71d9
DEPENDS=""

build() {
	# maketab runs at build time, so it is built for the host.
	make -j"$(nproc)" CC="$CC" HOSTCC=cc CFLAGS=-O2 YACC='bison -d' \
	    a.out > make.log 2>&1 || { grep -E 'error' make.log | head -30; exit 1; }
}

install() {
	mkdir -p "$destdir/bin"
	cp a.out "$destdir/bin/awk"
	llvm-strip --strip-debug "$destdir/bin/awk"
}
