# SPDX-License-Identifier: BSD-2-Clause
#
# Kestrel build.  Everything is compiled with clang for a bare i686 target
# and linked with lld; the host's libc is never used.
#
#   make            build kernel, libc, userland and the initrd
#   make run        boot in QEMU on the serial console
#   make run-vga    boot in QEMU with a VGA window
#   make test       boot in QEMU and run the system test suite
#   make iso        bootable CD image (GRUB), e.g. for VirtualBox
#   make clean

CC	:= clang
LD	:= ld.lld
AR	:= llvm-ar
QEMU	:= qemu-system-i386
PYTHON	:= python3

B	:= build

TARGET	:= --target=i686-unknown-none-elf -march=i686
WARN	:= -Wall -Wextra -Wno-unused-parameter -Wstrict-prototypes \
	   -Wmissing-prototypes -Wshadow -Wpointer-arith -Wvla
COMMON	:= $(TARGET) -std=c11 -O2 -g -ffreestanding -fno-pic -fno-pie \
	   -fno-stack-protector -fno-omit-frame-pointer -fno-asynchronous-unwind-tables \
	   $(WARN) -MMD -MP

# The kernel must never touch the FPU: user FPU state lives in the
# registers while the kernel runs.
KCFLAGS	:= $(COMMON) -mno-sse -mno-mmx -mno-80387 -nostdinc \
	   -isystem $(shell $(CC) -print-resource-dir)/include \
	   -Iinclude -Ikernel/include
KLDFLAGS := -T kernel/kernel.ld -nostdlib --no-pie -z max-page-size=4096

UCFLAGS	:= $(COMMON) -mno-sse -mno-mmx -nostdinc -Ilibc/include -Iinclude \
	   -isystem $(shell $(CC) -print-resource-dir)/include
ULDFLAGS := -nostdlib --no-pie -static -z max-page-size=4096 \
	    --image-base=0x08048000 --eh-frame-hdr \
	    --strip-debug

# ----------------------------------------------------------------- kernel

KSRCS	:= $(wildcard kernel/*.c kernel/*/*.c kernel/arch/i386/*.c) \
	   $(wildcard kernel/arch/i386/*.S) common/arith64.c
KOBJS	:= $(patsubst %,$(B)/k/%.o,$(basename $(KSRCS)))

$(B)/k/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(KCFLAGS) -c $< -o $@

$(B)/k/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(KCFLAGS) -c $< -o $@

$(B)/kernel.elf: $(KOBJS) kernel/kernel.ld
	$(LD) $(KLDFLAGS) -o $@ $(KOBJS)

# ------------------------------------------------------------------- libc

LSRCS	:= $(wildcard libc/src/*.c libc/src/*/*.c libc/src/*.S) common/arith64.c
LOBJS	:= $(patsubst %,$(B)/u/%.o,$(basename $(LSRCS)))
CRT0	:= $(B)/u/libc/crt/crt0.o
CRTDSO	:= $(B)/u/libc/crt/crtdso.o

$(B)/u/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -c $< -o $@

$(B)/u/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -c $< -o $@

$(B)/libc.a: $(LOBJS)
	@rm -f $@
	$(AR) rcs $@ $^

# libc.so: the same sources built position-independent, plus the dynamic
# linker, which it doubles as.  The static-only dlfcn.c stays out.
# Functions bind within the library; data goes through the GOT, so that
# a program's copy of a libc variable (R_386_COPY) is the one libc uses.
SOSRCS	:= $(filter-out libc/src/dlfcn.c,$(LSRCS)) \
	   $(wildcard libc/ldso/*.c libc/ldso/*.S)
SOOBJS	:= $(patsubst %,$(B)/pic/%.o,$(basename $(SOSRCS)))

$(B)/pic/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -fPIC -c $< -o $@

$(B)/pic/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -fPIC -c $< -o $@

$(B)/libc.so: $(SOOBJS)
	$(LD) -shared -nostdlib -soname libc.so -Bsymbolic-functions \
	    --hash-style=both -z max-page-size=4096 -z now --eh-frame-hdr \
	    -e _dlstart -o $@ $^

# ---------------------------------------------------------------- sysroot

# Headers and libraries for building third-party software with
# toolchain/kestrel-cc (see ports/).
SYSROOT	:= $(B)/sysroot

sysroot: $(B)/libc.a $(B)/libc.so $(CRT0) $(CRTDSO)
	@mkdir -p $(SYSROOT)/usr/include $(SYSROOT)/usr/lib
	cp -R libc/include/. $(SYSROOT)/usr/include/
	cp -R include/abi $(SYSROOT)/usr/include/
	cp $(B)/libc.a $(B)/libc.so $(CRT0) $(CRTDSO) $(SYSROOT)/usr/lib/
	for lib in m pthread rt dl util termcap; do \
		llvm-ar rcs $(SYSROOT)/usr/lib/lib$$lib.a; done

# --------------------------------------------------------------- userland

# Each user/bin/NAME.c and user/sbin/NAME.c becomes one program.
BINS	:= $(patsubst user/bin/%.c,%,$(wildcard user/bin/*.c))
SBINS	:= $(patsubst user/sbin/%.c,%,$(wildcard user/sbin/*.c))
UPROGS	:= $(addprefix $(B)/root/bin/,$(BINS)) \
	   $(addprefix $(B)/root/sbin/,$(SBINS)) $(B)/root/bin/sh

# The shell is large enough to be split across several files.
SH_OBJS	:= $(patsubst %.c,$(B)/u/%.o,$(wildcard user/sh/*.c))

$(B)/root/bin/sh: $(SH_OBJS) $(CRT0) $(B)/libc.a
	@mkdir -p $(@D)
	$(LD) $(ULDFLAGS) -o $@ $(CRT0) $(SH_OBJS) $(B)/libc.a

$(B)/root/bin/%: $(B)/u/user/bin/%.o $(CRT0) $(B)/libc.a
	@mkdir -p $(@D)
	$(LD) $(ULDFLAGS) -o $@ $(CRT0) $< $(B)/libc.a

$(B)/root/sbin/%: $(B)/u/user/sbin/%.o $(CRT0) $(B)/libc.a
	@mkdir -p $(@D)
	$(LD) $(ULDFLAGS) -o $@ $(CRT0) $< $(B)/libc.a

# ------------------------------------------------------------------ tests

# Test programs and scripts are installed under /test in the image.
TPROGS	:= $(patsubst tests/c/%.c,$(B)/root/test/bin/%,$(wildcard tests/c/*.c))
TSCRIPTS := $(wildcard tests/sh/*)

$(B)/root/test/bin/%: $(B)/u/tests/c/%.o $(CRT0) $(B)/libc.a
	@mkdir -p $(@D)
	$(LD) $(ULDFLAGS) -o $@ $(CRT0) $< $(B)/libc.a

# The dynamic linking test is linked against libc.so and two libraries.
TLIBS	:= $(B)/root/test/lib/libdyn.so $(B)/root/test/lib/libplugin.so
SOLDFLAGS := -nostdlib -z max-page-size=4096 --hash-style=both --eh-frame-hdr

$(B)/root/test/lib/%.so: $(B)/pic/tests/dyn/%.o $(B)/libc.so
	@mkdir -p $(@D)
	$(LD) $(SOLDFLAGS) -shared -soname $(@F) -o $@ $< $(B)/libc.so

$(B)/root/test/bin/dynamic: $(B)/u/tests/c/dynamic.o $(CRT0) $(TLIBS)
	@mkdir -p $(@D)
	$(LD) $(SOLDFLAGS) --no-pie --dynamic-linker=/lib/ld-kestrel.so.1 \
	    --image-base=0x08048000 -rpath /test/lib -o $@ $(CRT0) $< \
	    $(B)/root/test/lib/libdyn.so $(B)/libc.so

# ------------------------------------------------------------------ ports

# Third-party software built from upstream sources (needs network access
# the first time, to fetch them).  See ports/README.md.
PORTS	:= awk zsh yyjson fastfetch

# The X Window System and the XFCE desktop, each after what it needs.
X11_PORTS := xorgproto xtrans libxau xcb-proto libxcb xcb-util libx11 \
	libxext libxrender libxfixes libxi libxrandr libxcursor libxdamage \
	libxcomposite libxinerama libxtst libxres libice libsm libxt libxmu \
	libxpm libxaw zlib libpng freetype libfontenc libxfont libxkbfile \
	pixman x11-xkb-utils xkeyboard-config xbitmaps xorg-server x11-apps \
	x11-xserver-utils iceauth twm xinit xterm
GTK_PORTS := libffi pcre2 expat glib libcxx fontconfig fribidi harfbuzz \
	cairo pango libxml2 shared-mime-info gdk-pixbuf libepoxy dbus \
	at-spi2-core libcroco librsvg fonts-dejavu hicolor-icon-theme \
	adwaita-icon-theme adwaita-icon-theme-legacy gtk3
XFCE_PORTS := startup-notification libxfce4util xfconf libxfce4ui garcon \
	exo libwnck3 libdisplay-info libxfce4windowing libnotify libyaml \
	xfwm4 xfce4-panel xfdesktop xfce4-session xfce4-settings thunar \
	lz4 simdutf fmt fast-float vte xfce4-terminal
DESKTOP_PORTS := $(X11_PORTS) $(GTK_PORTS) $(XFCE_PORTS)

ports: sysroot
	for p in $(PORTS); do sh ports/lib.sh ports/$$p || exit 1; done

desktop: ports
	for p in $(DESKTOP_PORTS); do sh ports/lib.sh ports/$$p || exit 1; done

# ----------------------------------------------------------------- initrd

ROOTFS	:= $(shell find rootfs -type f 2>/dev/null)

# Ports go in without what is only for building: headers, static
# libraries, pkg-config files, documentation, message catalogues.
PORTS_EXCLUDE := ./usr/include ./usr/lib/pkgconfig ./usr/share/pkgconfig \
	./usr/share/man ./usr/share/doc ./usr/share/info ./usr/share/aclocal \
	./usr/share/gtk-doc ./usr/share/locale ./usr/share/xcb ./usr/lib/cmake \
	'./usr/lib/python3*' '*.a'

$(B)/initrd.tar: $(UPROGS) $(TPROGS) $(ROOTFS) $(TSCRIPTS) $(B)/libc.so \
    $(wildcard $(B)/ports-root/var/db/ports/*)
	@mkdir -p $(B)/root/test/sh $(B)/root/lib
	cp $(B)/libc.so $(B)/root/lib/libc.so
	ln -sf libc.so $(B)/root/lib/ld-kestrel.so.1
	cp -R rootfs/. $(B)/root/
	if [ -d $(B)/ports-root ]; then \
		tar -C $(B)/ports-root $(PORTS_EXCLUDE:%=--exclude=%) -cf - . | \
		    tar -C $(B)/root -xf -; fi
	ln -f $(B)/root/bin/chown $(B)/root/bin/chgrp
	cp tests/sh/run tests/sh/lib.sh $(B)/root/test/
	cp $(filter-out %/run %/lib.sh,$(TSCRIPTS)) $(B)/root/test/sh/
	tar --format=ustar --owner=0 --group=0 --numeric-owner \
	    --sort=name -C $(B)/root -cf $@ .

# -------------------------------------------------------------- top level

all: $(B)/kernel.elf $(B)/initrd.tar

QEMUFLAGS := -kernel $(B)/kernel.elf -initrd $(B)/initrd.tar -m 512M \
	     -no-reboot

# A BIOS-bootable CD image with GRUB as the boot loader.  Needs
# grub-mkrescue, the i386-pc GRUB modules and xorriso.
$(B)/kestrel.iso: $(B)/kernel.elf $(B)/initrd.tar boot/grub.cfg
	@rm -rf $(B)/iso
	@mkdir -p $(B)/iso/boot/grub
	cp $(B)/kernel.elf $(B)/initrd.tar $(B)/iso/boot/
	cp boot/grub.cfg $(B)/iso/boot/grub/
	grub-mkrescue -o $@ $(B)/iso 2>/dev/null

iso: $(B)/kestrel.iso

run-iso: $(B)/kestrel.iso
	$(QEMU) -cdrom $< -m 512M -serial stdio -no-reboot

run: all
	$(QEMU) $(QEMUFLAGS) -nographic

run-vga: all
	$(QEMU) $(QEMUFLAGS) -serial stdio

test: all
	$(PYTHON) tools/systest.py --kernel $(B)/kernel.elf \
	    --initrd $(B)/initrd.tar

clean:
	rm -rf $(B)

.PHONY: desktop all iso ports sysroot run run-iso run-vga test clean
.DEFAULT_GOAL := all
.SECONDARY:

-include $(shell find $(B)/k $(B)/u -name '*.d' 2>/dev/null)
