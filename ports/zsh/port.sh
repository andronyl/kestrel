# SPDX-License-Identifier: BSD-2-Clause
NAME=zsh
VERSION=5.9
URL=https://deb.debian.org/debian/pool/main/z/zsh/zsh_5.9.orig.tar.xz
SHA256=9b8d1ecedd5b5e81fbf1918e876752a7dd948e05c1a0dba10ab863842d45acd5
DEPENDS=""

build() {
	# zsh uses the terminfo calls only together with a full curses
	# library, which Kestrel does not have; with plain termcap its line
	# editor works the same.
	# Some checks run test programs, which cannot work when
	# cross-compiling; give Kestrel's answers.
	cat > config.site <<-'SITE'
	ac_cv_func_setupterm=no
	zsh_cv_64_bit_type='long long'
	zsh_cv_64_bit_utype='unsigned long long'
	zsh_cv_sys_path_dev_fd=/dev/fd
	SITE
	CONFIG_SITE=$PWD/config.site ./configure --host=$HOST --build=$BUILD \
	    --prefix=/usr --bindir=/bin --sysconfdir=/etc \
	    --enable-etcdir=/etc --disable-dynamic --disable-gdbm \
	    --disable-pcre --disable-cap --disable-locale --disable-multibyte \
	    > configure.log 2>&1 || { tail -30 configure.log; exit 1; }

	# Without dynamic loading, optional modules must be linked in.  These
	# are the ones whose system interfaces Kestrel provides.
	for m in clone deltochar files mapfile mathfunc nearcolor newuser \
	    param/private regex stat system zprof zselect; do
		sed -i "s|^name=zsh/$m \(.*\) link=no |name=zsh/$m \1 link=static |" \
		    config.modules
	done
	make prep > /dev/null
	make -j"$(nproc)" > make.log 2>&1 || { grep -E 'error|Error' make.log | head -40; exit 1; }
}

# Shell functions for completion, prompts and the line editor.  zsh
# looks for them, all in one directory, under $fndir.
FUNCTION_DIRS="Completion/Base Completion/Zsh Completion/Unix
	Functions/Misc Functions/Prompts Functions/Zle Functions/Chpwd"

install() {
	mkdir -p "$destdir/bin"
	cp Src/zsh "$destdir/bin/zsh"
	llvm-strip --strip-debug "$destdir/bin/zsh"

	fndir=$destdir/usr/share/zsh/$VERSION/functions
	rm -rf "$fndir"
	mkdir -p "$fndir"
	# compinit and its helpers sit at the top of Completion/.
	find Completion -maxdepth 1 -type f -name 'comp*' -exec cp {} "$fndir/" \;
	for d in $FUNCTION_DIRS; do
		find "$d" -type f ! -name '.*' -exec cp {} "$fndir/" \;
	done
}
