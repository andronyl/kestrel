# Kestrel

Kestrel is a small Unix-like operating system for 32-bit x86, written from
scratch: a kernel, a C library, a POSIX shell and the core utilities. None of
that code comes from another system. The build needs clang and lld, and takes
nothing from the host beyond the compiler's freestanding headers
(`stdint.h`, `stdarg.h`).

Third-party programs are built separately, from their unmodified upstream
sources plus small patches, by the ports in [ports/](ports): zsh (the
default login shell), fastfetch and awk, and a graphical desktop: the X
Window System and XFCE, with everything they need, 90 ports in all.

It aims at the POSIX.1-2017 programming model: `fork`/`exec`/`wait`, process
groups and sessions, POSIX signals, a hierarchical file system with
permissions, pipes and FIFOs, and terminals with termios and job control. A
shell script written for POSIX `sh`, using the utilities listed below, should
run unchanged.

![Kestrel booted in QEMU](docs/screenshot.png)

![The XFCE desktop on Kestrel](docs/xfce.png)

## Building and running

You need clang, lld (`ld.lld`, `llvm-ar`), GNU make, GNU tar and
`qemu-system-i386`. To build a bootable ISO you also need GRUB (see below). On Debian or Ubuntu:

    apt install clang lld llvm make tar qemu-system-x86

Then:

    make            # kernel, libc, userland and the initrd
    make run        # boot on the serial console in this terminal
    make run-vga    # boot in a QEMU window (keyboard and VGA text mode)
    make test       # boot and run the system test suite
    make ports      # fetch and build zsh, fastfetch, awk (needs network,
                    # cmake, ninja and bison)

`make run` puts the console on your terminal. Exit QEMU with `Ctrl-A x`.

### The desktop

    make desktop    # the X server, GTK and XFCE (after make ports)
    make run-vga    # then, at the prompt: startxfce4

`make desktop` builds about 90 ports in dependency order and takes an hour
or more. Besides the tools above it needs those of the projects it builds:
on Debian or Ubuntu,

    apt install meson ninja-build cmake pkg-config python3 bison flex gperf \
        autoconf automake libtool gettext xsltproc intltool \
        libglib2.0-dev-bin libgtk-3-bin shared-mime-info

(the last three for the GLib code generators and the icon and MIME
caches, which are built on the build machine).

`startxfce4` starts the X server on the frame buffer, a D-Bus session
bus and the XFCE session: the window manager, panel, desktop, Thunar and
xfce4-terminal. The image is then about 100 MB and lives in memory, so give
the VM 512 MB or more. `X` alone, with `xterm` and `twm`, is the plain X11
environment. There is no OpenGL and no network; the panel's web browser
and mail launchers have nothing to start.

### VirtualBox, other emulators, real hardware

    make iso        # build/kestrel.iso: a BIOS-bootable CD image using GRUB

This needs `grub-mkrescue`, the BIOS GRUB modules and `xorriso`
(`apt install grub-pc-bin grub-common xorriso mtools`). To run it in
VirtualBox:

1. Create a VM: type **Other**, version **Other/Unknown** (32-bit), 512 MB
   of memory or more (the desktop lives in memory), and no hard disk.
2. In **System**, keep the BIOS firmware (leave **Enable EFI** off).
3. In **Storage**, attach `kestrel.iso` to the optical drive.
4. Start the VM. GRUB boots Kestrel after three seconds.

The console is the VM window. The kernel also writes to COM1, so enabling
a serial port in VirtualBox gives a second copy of the console.

The kernel is a Multiboot ELF, so other Multiboot loaders work too. Pass
`initrd.tar` as the first module. The kernel command line accepts
`init=/path/to/program`; the GRUB menu has an entry using `init=/bin/sh`.

## What is in it

**Kernel** (`kernel/`)

- Higher-half i386 kernel with 4 KiB paging and all physical memory
  mapped at `0xC0000000`
- Processes with per-process address spaces: copy-on-write `fork`,
  demand-zero heap and stack, ELF `execve` and `#!` scripts
- Round-robin preemptive scheduling of user processes. The kernel itself
  is not preemptible.
- POSIX signals: `sigaction`, masks, `sigsuspend`, user handlers with a
  `sigreturn` trampoline, `SA_RESTART`, stop/continue, and `SIGCHLD`
  semantics including `SA_NOCLDSTOP` and `SA_NOCLDWAIT`
- Process groups, sessions and controlling terminals; `SIGTTIN` and
  `SIGTTOU` for background jobs
- Users and groups with real, effective and saved IDs, and permission
  checks throughout the VFS
- A VFS with mount points, hard and symbolic links, and atomic `rename`.
  The root is a tmpfs populated at boot from a ustar archive. Also devfs
  (`/dev`) and procfs (`/proc`).
- Pipes and named FIFOs with `PIPE_BUF` atomicity
- `poll`/`select`, POSIX record locks (`fcntl` `F_SETLK`), resource
  limits, `statvfs`, and the `*at()` family of path calls
- `/proc/<pid>/fd` and `/dev/fd`, and `/proc/<pid>/exe`
- A termios line discipline: canonical editing (erase, word-erase,
  kill, EOF), echo, `VMIN`/`VTIME`, and `^C`/`^\`/`^Z` signals
- Disks on IDE, AHCI (SATA), NVMe and virtio-blk controllers, with MBR
  and GPT partitions, as block devices named as on Linux (`/dev/sda1`,
  `/dev/nvme0n1p1`, `/dev/vda`); `/proc/partitions` lists them
- Drivers for VGA text mode with ANSI escapes, the PS/2 keyboard and
  mouse, the 16550 UART, the 8254 timer, the CMOS clock, and a frame
  buffer (`/dev/fb0`) on the Bochs/VirtualBox graphics adapter
- Threads: POSIX threads on kernel threads, with thread-local storage
  (`__thread`) and futex-based mutexes, condition variables, read-write
  locks, barriers and semaphores
- Shared libraries: `libc.so` is also the dynamic linker
  (`/lib/ld-kestrel.so.1`), with `dlopen`, `dlsym`, `dladdr`,
  `dl_iterate_phdr`, and thread-local storage in libraries
- Unix domain sockets, with descriptor passing and peer credentials
- Pseudo-terminals (`/dev/ptmx`, `/dev/pts`) and POSIX shared memory
- `mmap`, `munmap` and `mprotect`: anonymous and file mappings, shared
  or private, and device memory
- 116 system calls; [docs/design.md](docs/design.md) lists them

**C library** (`libc/`): stdio, a `printf`/`scanf` family including
floating point, `malloc`, strings, `stdlib`, wrappers for every system
call, signals, `setjmp`/`sigsetjmp`, dirent, termios, time and
`strftime`, `getopt`, passwd/group lookup, `fnmatch`, POSIX regular
expressions (`regcomp`/`regexec`, basic and extended), POSIX threads,
`posix_spawn`, a
libm on the x87 FPU, termcap, the C and C.UTF-8 locales with wide
characters, and address conversion (`inet_pton`/`inet_ntop`).

**Shell** (`user/sh/`): the full grammar of XCU 2.10, including
here-documents, functions, `case`, and all loop forms. Word expansion
covers parameter expansion (including the `%`/`#` pattern forms), command
substitution, arithmetic, field splitting and pathname expansion. It also
has traps, `set -eux`, `getopts`, `read`, and job control (`jobs`, `fg`,
`bg`, `wait`, `kill %n`).

**Utilities** (`user/bin/`): `basename cat chgrp chmod chown clear cmp cp
cut date diff dirname echo env expr false find grep head id kill ln ls mkdir
mv printf ps pwd rm rmdir sed sleep sort stty tail tee test [ touch tr true
uname uniq wc xargs yes`, and `init`.

**Ports** (`ports/`): each port is a `port.sh` naming the upstream source
(fetched from the Debian archive and checked against a SHA-256 sum), a
`build` and an `install` step, and any patches. `make ports` builds them
with the cross toolchain in [toolchain/](toolchain): `kestrel-cc`, a clang
driver for the Kestrel sysroot, plus a CMake toolchain file and a
`config.sub` entry for autoconf (`i686-pc-kestrel`). Installed ports are
listed in `/var/db/ports`.

| Port | What it needed from Kestrel |
|---|---|
| zsh 5.9 | termcap, `getrusage`, record locks, `/dev/fd`, libm; passes 37 of zsh's own test files, and the rest are skipped for want of ptys or fail on locale details |
| fastfetch 2.71 | a Kestrel platform backend (CPU via CPUID, memory, disks via `/proc/mounts` and `statvfs`, packages), `posix_spawn`, `*at()` calls |
| awk (one-true-awk) | locales, `SA_SIGINFO`, `random` |
| X.Org server 21.1 | a driver of its own (Xkestrel, a kdrive server on `/dev/fb0`, `/dev/kbd` and `/dev/mouse`), Unix sockets, `mmap` of the frame buffer |
| libX11, libxcb and the other X libraries; xterm, twm, xinit | ptys, `poll`, shared libraries |
| GLib 2.88 | threads, futexes, `posix_spawn`, credentials over Unix sockets (a small patch tells GLib Kestrel has Linux's `SO_PEERCRED`) |
| libc++ 19 (with libc++abi and libunwind) | C++ support in the C headers, `__cxa_atexit`, the POSIX 2008 `*_l` functions, wide stdio; a small patch describing Kestrel |
| HarfBuzz, FreeType, Fontconfig, cairo, Pango, GTK 3.24 | thread-safe stdio, memory streams, the rest of C99's `<math.h>` |
| D-Bus 1.16 | `SO_PEERCRED`, `setgroups` |
| XFCE 4.20 (xfwm4, panel, desktop, session, settings, Thunar) | `getopt_long`, `daemon`, `<search.h>` |
| VTE 0.84 and xfce4-terminal 1.2 | `<fenv.h>`, `TIOCSCTTY` on an already-controlling terminal; patches for VTE's descriptor-limit lookup |

## How POSIX-compliant is it?

Kestrel has not been certified and does not claim to conform. Full
conformance means the whole of POSIX.1: well over a thousand interfaces,
plus some 160 utilities. What exists is implemented to the standard, and
the test suite checks behaviour against it, but a lot does not exist yet:

- **No networking.** Unix domain sockets work (stream, datagram, passing
  descriptors), but there is no network stack, so `AF_INET` sockets fail.
- **No persistent storage.** Disks can be read and written as block
  devices, but there is no disk file system. Everything lives in RAM and
  is rebuilt from the initrd at each boot.
- **No `aio` or message queues.** Thread cancellation is acted on only at
  `pthread_testcancel()`: system calls are not cancellation points.
- **One CPU. Two locales**, POSIX and C.UTF-8.
- **No lazy binding or unloading.** The dynamic linker binds every symbol
  at start-up, and `dlclose()` leaves libraries loaded.
- **Missing utilities**, including `vi`, `make`, `od`, `tar`, `more` and
  `man`.

The regex engine finds the leftmost match, but among matches starting at
the same place it prefers the one a backtracking engine finds rather than
the POSIX longest one. This changes what subexpressions capture, never
whether a line matches.

## Tests

`make test` runs [tools/systest.py](tools/systest.py). It boots the
system in QEMU and types at the shell to check line editing, `^C`, `^Z`,
`fg`, `bg` and `SIGTTIN`. It then runs `/test/run` inside the system, which
executes:

- C programs in [tests/c](tests/c) covering processes and copy-on-write,
  signals, the file system and permissions, pipes and FIFOs, and libc
- Shell scripts in [tests/sh](tests/sh) covering the shell language and
  every utility

The suite currently makes 434 checks, and all of them pass. When zsh is
installed it also checks zsh itself. The console
log is saved to `build/systest.log`.

## Layout

    include/abi/     types, constants and structures shared by kernel and libc
    kernel/          the kernel (arch/i386, mm, proc, fs, dev, sys, lib)
    libc/            the C library (include/, src/, crt/)
    common/          code built into both (64-bit division helpers)
    user/sh/         the shell
    user/bin/        utilities, one file each
    user/sbin/       init
    rootfs/          files copied into the root file system
    tests/           test programs and scripts
    tools/           the QEMU test harness
    toolchain/       cross-compiler driver and build-system files for ports
    ports/           third-party programs: source, checksum, patches, recipe
    docs/            design notes

## License

BSD 2-Clause; see [LICENSE](LICENSE).
