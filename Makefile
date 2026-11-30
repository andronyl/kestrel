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
ULDFLAGS := -T user/user.ld -nostdlib --no-pie -static -z max-page-size=4096 \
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

$(B)/u/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -c $< -o $@

$(B)/u/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -c $< -o $@

$(B)/libc.a: $(LOBJS)
	@rm -f $@
	$(AR) rcs $@ $^

# ---------------------------------------------------------------- sysroot

# Headers and libraries for building third-party software with
# toolchain/kestrel-cc (see ports/).
SYSROOT	:= $(B)/sysroot

sysroot: $(B)/libc.a $(CRT0)
	@mkdir -p $(SYSROOT)/usr/include $(SYSROOT)/usr/lib
	cp -R libc/include/. $(SYSROOT)/usr/include/
	cp -R include/abi $(SYSROOT)/usr/include/
	cp $(B)/libc.a $(CRT0) user/user.ld $(SYSROOT)/usr/lib/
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

$(B)/root/bin/sh: $(SH_OBJS) $(CRT0) $(B)/libc.a user/user.ld
	@mkdir -p $(@D)
	$(LD) $(ULDFLAGS) -o $@ $(CRT0) $(SH_OBJS) $(B)/libc.a

$(B)/root/bin/%: $(B)/u/user/bin/%.o $(CRT0) $(B)/libc.a user/user.ld
	@mkdir -p $(@D)
	$(LD) $(ULDFLAGS) -o $@ $(CRT0) $< $(B)/libc.a

$(B)/root/sbin/%: $(B)/u/user/sbin/%.o $(CRT0) $(B)/libc.a user/user.ld
	@mkdir -p $(@D)
	$(LD) $(ULDFLAGS) -o $@ $(CRT0) $< $(B)/libc.a

# ------------------------------------------------------------------ tests

# Test programs and scripts are installed under /test in the image.
TPROGS	:= $(patsubst tests/c/%.c,$(B)/root/test/bin/%,$(wildcard tests/c/*.c))
TSCRIPTS := $(wildcard tests/sh/*)

$(B)/root/test/bin/%: $(B)/u/tests/c/%.o $(CRT0) $(B)/libc.a user/user.ld
	@mkdir -p $(@D)
	$(LD) $(ULDFLAGS) -o $@ $(CRT0) $< $(B)/libc.a

# ------------------------------------------------------------------ ports

# Third-party software built from upstream sources (needs network access
# the first time, to fetch them).  See ports/README.md.
PORTS	:= awk zsh yyjson fastfetch

ports: sysroot
	for p in $(PORTS); do sh ports/lib.sh ports/$$p || exit 1; done

# ----------------------------------------------------------------- initrd

ROOTFS	:= $(shell find rootfs -type f 2>/dev/null)

$(B)/initrd.tar: $(UPROGS) $(TPROGS) $(ROOTFS) $(TSCRIPTS) \
    $(wildcard $(B)/ports-root/bin/*)
	@mkdir -p $(B)/root/test/sh
	cp -R rootfs/. $(B)/root/
	if [ -d $(B)/ports-root ]; then cp -R $(B)/ports-root/. $(B)/root/; fi
	ln -f $(B)/root/bin/chown $(B)/root/bin/chgrp
	cp tests/sh/run tests/sh/lib.sh $(B)/root/test/
	cp $(filter-out %/run %/lib.sh,$(TSCRIPTS)) $(B)/root/test/sh/
	tar --format=ustar --owner=0 --group=0 --numeric-owner \
	    --sort=name -C $(B)/root -cf $@ .

# -------------------------------------------------------------- top level

all: $(B)/kernel.elf $(B)/initrd.tar

QEMUFLAGS := -kernel $(B)/kernel.elf -initrd $(B)/initrd.tar -m 128M \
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
	$(QEMU) -cdrom $< -m 128M -serial stdio -no-reboot

run: all
	$(QEMU) $(QEMUFLAGS) -nographic

run-vga: all
	$(QEMU) $(QEMUFLAGS) -serial stdio

test: all
	$(PYTHON) tools/systest.py --kernel $(B)/kernel.elf \
	    --initrd $(B)/initrd.tar

clean:
	rm -rf $(B)

.PHONY: all iso ports sysroot run run-iso run-vga test clean
.DEFAULT_GOAL := all
.SECONDARY:

-include $(shell find $(B)/k $(B)/u -name '*.d' 2>/dev/null)
