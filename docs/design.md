# Kestrel design notes

This document describes how the kernel is put together. It is meant to be
read alongside the source, which explains the details where they occur.

## Boot

The boot loader (QEMU's built-in Multiboot loader, or GRUB) loads the
kernel at 1 MiB physical and jumps to `_start` in
`kernel/arch/i386/boot.S` with paging off. `_start` and the Multiboot
header live in a small `.boot` section linked at their physical
addresses, so the ELF entry point is valid for any Multiboot loader. `_start` installs a temporary
page directory that maps the first 16 MiB both at 0 and at `0xC0000000`,
enables paging, and jumps to the higher-half address. `kmain`
(`kernel/main.c`) then:

1. sets up the serial port and VGA screen for kernel messages;
2. loads the GDT, IDT and remapped PIC, and initialises the FPU;
3. builds the physical frame allocator from the Multiboot memory map
   (`mm/pmm.c`), replaces the boot page tables with the permanent kernel
   mapping (`mm/vmm.c`), and reserves the kernel heap (`mm/kheap.c`);
4. starts the clock, keyboard and console;
5. creates the tmpfs root, unpacks the initrd into it, and mounts devfs
   on `/dev` and procfs on `/proc`;
6. creates process 1 from `/sbin/init`, with the console on fds 0–2, and
   enters the scheduler.

## Memory

    0x00000000  unmapped (NULL dereferences fault)
    0x08048000  program text and data, from the ELF file
         ...    heap: from the end of the image up to brk, demand-zero
         ...    mmap() areas, allocated downwards from 0xBF7EF000
    0xBF7F0000  stack limit (8 MiB below the stack top)
    0xBFFF0000  stack top, demand-zero, grows down
    0xC0000000  kernel: physical memory mapped linearly, up to 896 MiB

The kernel half of every page directory is copied from one master
directory built at boot from 4 MiB pages. Since the kernel never adds
mappings later, the copies never need to be synchronised.

Physical frames have a 16-bit reference count (`mm/pmm.c`). `fork` makes
every writable page read-only and marks it with a software PTE bit,
`PTE_COW`, in both parent and child. The first write faults, and
`as_fault()` either takes the page over (refcount 1) or copies it. The same
function supplies zero-filled pages for the heap and stack on first touch.

`mmap()` creates areas (`struct vm_area`), kept in a sorted list per
address space. The program's ELF segments are areas too, so `mprotect()`
works on them; the heap and stack are not, since they grow on their own.
Pages are filled in on first touch. An anonymous private page is a
zeroed frame. A file page is the file's own frame, which tmpfs keeps in a
per-file table (`getpage`). `MAP_SHARED` maps that frame writable and
marks the PTE `PTE_SHARED`, so `fork` shares it instead of copying it.
`MAP_PRIVATE` maps it copy-on-write. Shared anonymous memory is an unnamed
tmpfs file. Device memory, such as a frame buffer, is mapped with
`PTE_NOREF`, because those frames are not RAM and have no reference
count. `PROT_NONE` clears `PTE_U`, which keeps the page but denies user
access.

The kernel validates user pointers before touching them
(`mm/uaccess.c`). A range check walks the page tables and resolves any
copy-on-write or demand-zero pages in the range. The kernel is not
preemptible, so a checked range stays valid until the system call sleeps,
and the kernel copies to and from user memory with plain `memcpy`. If
another thread unmaps the range while the call sleeps, the kernel's write
faults. The fault handler then maps a scratch page so the call can
finish, and the process gets `SIGSEGV` on its way back to user mode.

The kernel heap is one physically contiguous region (a quarter of RAM,
between 4 and 64 MiB) managed by a boundary-tag allocator with immediate
coalescing. It holds kernel objects, but not file data: tmpfs stores that
in page frames.

## Processes and scheduling

`struct proc` (`kernel/include/proc.h`) sits in a fixed table of 256
slots. Each slot is a thread; a process is a group of threads with the
same `tgid` (the pid of its first thread, the leader). Threads share a
reference-counted address space, descriptor table and set of signal
dispositions. Process attributes that live in each thread (credentials,
working directory, umask, limits, process group, terminal) are copied
to the other threads by the system calls that change them. Each thread
has a 16 KiB kernel stack. A trap from user mode
always enters at the top of that stack, so the `struct trapframe` built by
`arch/i386/entry.S` is at a fixed place.

The scheduler (`proc/sched.c`) runs on the boot stack. A process gives
up the CPU by calling `sched()`, which switches to the scheduler with
`swtch()`. The scheduler then picks the next runnable process in round-robin
order and switches to it. Because the kernel is not preemptible, the
timer interrupt only sets `need_resched`. The switch happens when the
interrupted process is about to return to user mode, at the end of
`trap()`.

`sleep_on(chan)` and `wakeup(chan)` work as in classic Unix. An
interruptible sleep returns `-ERESTARTSYS` when a signal arrives; see
signals below. Interrupt handlers do not allocate memory or sleep. They
only move data into buffers and call `wakeup()`, so disabling interrupts
is the only locking the kernel needs.

`thread_create` starts a thread on a new stack. A thread's exit zeroes
and futex-wakes a word the C library names (`clear_tid`), which is how
`pthread_join` knows the thread has finished with its stack. `exit`
ends every thread; the last thread out makes the leader a zombie for
the parent. A signal sent to a process goes to a thread that does not
block it; fatal, stop and continue actions apply to all the threads.
`execve` from a multithreaded process first ends the other threads, and
a non-leader that execs takes over the leader's pid.

Each thread has a thread pointer, the base of a user `%gs` segment that
the scheduler reloads on every switch (`set_tls`). Futexes sleep on the
physical address of the user word, so they work between processes
sharing memory as well as between threads.

A process that exits becomes a zombie at once, but it cannot free the
stack it is running on. The scheduler frees its kernel stack and address
space as soon as it has switched away. The `struct proc` stays until the
parent collects the status with `waitpid`.

The x87 FPU state is saved and restored by the scheduler on every switch.
The kernel is built with `-mno-80387`, so it never touches the FPU itself.

## Signals

Sending a signal (`proc/signal.c`) sets a bit in the target's pending set.
If the target is in an interruptible sleep and the signal is not blocked,
it is made runnable. Generation-time effects happen immediately:
`SIGCONT` resumes a stopped process even if the signal is blocked, and
stop and continue signals cancel each other's pending instances.

Signals are acted on in `signal_deliver()`, called on every return to
user mode. Default actions terminate, stop or ignore the process. A user
handler gets a frame pushed on the user stack with the interrupted
registers and the old signal mask. The handler's return address is the
`sa_restorer` that libc supplies (`__restore_rt` in `libc/src/arch.S`),
which calls `sigreturn()`.

Blocking system calls return the internal codes `ERESTARTSYS` or
`ERESTARTNOHAND` when interrupted. At delivery time these become `EINTR`
or a transparent restart (the saved `eip` is moved back over
`int $0x80`), depending on `SA_RESTART` and whether a handler ran.

## Files

The VFS (`fs/vfs.c`) works on reference-counted inodes. A file system
provides `inode_ops` (directory and namespace operations) and `file_ops`
(I/O on open files). An inode is freed when it has neither links nor
references, which gives the Unix behaviour where an unlinked file stays
usable while it is open.

Path resolution walks one component at a time. It checks search
permission on each directory, follows symbolic links (up to eight), and
crosses mount points in both directions via `inode->mounted` and
`inode->covered`.

| File system | Purpose |
|---|---|
| tmpfs (`fs/tmpfs.c`) | The root. Files are heap buffers; directories are linked lists. |
| devfs (`fs/devfs.c`) | `/dev`: `null`, `zero`, `full`, `random`, `urandom`, `tty`, `console`, `ptmx`, `fb0`, `kbd`, `mouse`, disks and partitions (`sda`, `sda1`, ...), `fd` (a link to `/proc/self/fd`), `pts/`, and `shm/` (a tmpfs, for `shm_open`). |
| procfs (`fs/procfs.c`) | `/proc`: `uptime`, `meminfo`, `mounts`, `partitions`, `disks`, `self`, and per process `stat`, `exe` and `fd/`. |

Opening `/proc/<pid>/fd/<n>` does not open the file again: the inode's
`open_existing` operation returns another reference to the same open
file, so the offset and status flags are shared, as with `dup`.

Record locks (`fs/lock.c`) hang off the inode as a list of byte ranges,
each owned by a process. Setting a lock carves the owner's existing ranges
so that a process never holds overlapping locks, and `F_SETLKW` sleeps on
the inode until a conflicting lock goes. A process's locks on a file are
dropped when it closes any descriptor for that file, as POSIX requires.

`poll` and `select` scan the descriptors with interrupts off and, if
nothing is ready, sleep on a single global channel that every `wakeup()`
also signals. This wakes pollers more often than needed, but means a
driver needs no knowledge of who is polling it.
| pipes (`fs/pipe.c`) | Anonymous pipes, and FIFOs created with `mkfifo`. |

## Terminals

`dev/tty.c` is a line discipline between a driver and processes. Drivers
call `tty_input()` from interrupt context. In canonical mode, input
collects in an edit buffer until a line delimiter moves it to the read
queue. Each queue slot carries flag bits, so line boundaries and
end-of-file survive buffering. `^C`, `^\` and `^Z` signal the foreground
process group.

The console is one terminal with two drivers. Output goes to both the VGA
screen and COM1; input comes from both the keyboard and COM1.

Pseudo-terminals (`dev/pty.c`) are the same line discipline with a
different driver: the slave's output goes into a buffer that the master
reads, and the master's writes are fed to `tty_input()`. Opening
`/dev/ptmx` creates a pair; the slave appears in `/dev/pts` once
`unlockpt()` has been called. Writers block when the other side's buffer
is full (`write_room`), so a fast program on a slow terminal emulator
waits instead of losing output. Closing the master hangs up the slave.

Job control follows XCU 2.11. The first terminal a session leader opens
(without `O_NOCTTY`) becomes its controlling terminal. A background
process that reads it gets `SIGTTIN`; one that writes to it gets
`SIGTTOU` if `TOSTOP` is set. When the controlling process exits, the
foreground group gets `SIGHUP`.

## Sockets

Unix domain sockets (`net/unix.c`) come in stream, datagram and
sequenced-packet types, named by a file (`bind` creates an `S_IFSOCK`
node whose inode points at the socket) or by a name in the abstract
namespace. Each socket has a receive queue of messages, limited to
256 KiB; a sender appends to the queue of the socket it sends to and
sleeps while it is full. Messages carry the sender's credentials and any
descriptors passed with `SCM_RIGHTS`, which hold references to the open
files until they are received. A stream read can span messages but stops
before one that carries descriptors, so they arrive with their own bytes.
A connecting socket is connected as soon as its connection is queued on
the listener; `accept` hands over the other end later. `SO_PEERCRED`
reports the peer's process and user. There is no collector for sockets
that end up passed over themselves.

There is no network stack: `AF_INET` sockets fail with `EAFNOSUPPORT`.

## Storage

The block layer (`dev/blk.c`) knows disks and partitions. A driver
registers a disk that can transfer whole 512-byte sectors; registration
reads its partition table (GPT, or MBR with logical partitions) and
makes a device node for the disk and each partition, named as Linux
names them. Reads and writes on a node are by the byte, through bounce
sectors at the ends. There is no request queue and no cache: a transfer
happens in the calling process, and a write is on the medium (its cache
flushed) when the call returns. Drivers start from `storage_init()` in
`main.c`, in this order, which sets the lettering when there are several:

| Driver | Controllers | Names |
|---|---|---|
| `dev/ata.c` | IDE (PCI 01:01), legacy ports or native-mode BARs; programmed I/O | `sda`... |
| `dev/ahci.c` | AHCI (PCI 01:06:01): Intel and AMD chipset SATA, VirtualBox's and QEMU's ICH | `sda`... |
| `dev/nvme.c` | NVMe (PCI 01:08:02) | `nvme0n1`... |
| `dev/virtio_blk.c` | virtio-blk, legacy (1af4:1001) and modern (1af4:1042) | `vda`... |

The three DMA drivers share a shape. The kernel maps memory linearly, so
a caller's buffer is physically contiguous and is handed to the device
as it is, by its physical address; only a buffer the device cannot
address (an odd one for AHCI, one not 4-byte aligned for NVMe) goes
through a bounce page. Each has one command in flight, polls for its
completion with the device's interrupts off, and gives up after 30
seconds. A stuck AHCI port is stopped and its link reset; an NVMe
controller or virtio device that stops answering is disabled, since its
queues are then out of step. Controllers that fail to initialise, or
devices the drivers do not handle (ATAPI drives, port multipliers,
sectors other than 512 bytes), are logged and skipped; boot carries on.

AHCI ports are taken from the firmware with the BIOS/OS handoff when the
HBA offers it, stopped, and given new command lists; a port whose link is
down but has a device present is brought up with a COMRESET. NVMe gets
an admin queue pair and one I/O queue pair shared by all namespaces;
transfers over two pages use a PRP list. Virtio-blk uses a split
virtqueue of three descriptors per request (header, data, status), over
the legacy I/O-port interface or the modern capability-based one.

`/proc/partitions` lists every disk and partition in Linux's format,
under the header `major minor  #blocks  name` and a blank line, with
sizes in KiB. `/proc/disks` lists whole disks with their models, one per
line as `name model` (`sda QEMU HARDDISK`); the model runs to the end of
the line and may contain spaces.

## Graphics and input

`dev/fb.c` drives the Bochs graphics adapter, which QEMU's standard VGA
and VirtualBox's VBoxVGA both emulate: a few mode registers behind I/O
ports `0x1ce`/`0x1cf`, and a linear frame buffer at PCI BAR 0, found by
scanning PCI configuration space (`dev/pci.c`). `/dev/fb0` speaks the
Linux fbdev ioctls (`FBIOGET_VSCREENINFO` and friends), since that is
what X servers expect, and `mmap()` maps the frame buffer directly.

The adapter is switched on only while the console is in graphics mode
(`KDSETMODE` on `/dev/console`). In that mode console output goes to a
shadow buffer. The frame buffer overwrites the VGA font and text memory,
so `dev/vga.c` saves the VGA registers, palette and font at boot and puts
them back when the console returns to text. If the program that switched
to graphics exits without switching back, closing its descriptor does it.

`/dev/kbd` passes raw scan codes to a program that does its own keyboard
handling; while it is open the console gets no keys. `/dev/mouse` gives
PS/2 mouse packets, normalised to the four-byte IntelliMouse format.
Alt+SysRq prints the process table, for finding out what a stuck system
is waiting for.

## System calls

Calls use `int $0x80`: the number goes in `%eax` and up to six arguments
in `%ebx`, `%ecx`, `%edx`, `%esi`, `%edi`, `%ebp`. Results in `[-4095, -1]` are
negated errno values. The numbers are in `include/abi/syscall.h`.

| | |
|---|---|
| Processes | `exit fork execve waitpid getpid getppid brk times uname sched_yield` |
| Limits | `getrlimit setrlimit getrusage` |
| Identity | `getuid geteuid getgid getegid setuid setgid setreuid setregid` |
| Threads | `thread_create thread_exit set_tls gettid tgkill futex` |
| Jobs | `setpgid getpgid setsid getsid` |
| Signals | `kill sigaction sigprocmask sigpending sigsuspend sigreturn pause alarm` |
| Time | `nanosleep clock_gettime` |
| Files | `open close read write pread pwrite lseek dup dup2 dup3 pipe pipe2 fcntl ioctl ftruncate truncate poll statvfs fstatvfs` |
| Memory | `mmap munmap mprotect msync madvise` |
| Sockets | `socket socketpair bind listen accept4 connect getsockname getpeername sendmsg recvmsg shutdown setsockopt getsockopt readv writev` |
| Metadata | `stat lstat fstat chmod fchmod chown fchown utimens access umask` |
| Namespace | `mkdir rmdir mknod unlink link symlink readlink rename getdents chdir fchdir getcwd` |
| Relative | `openat fstatat faccessat mkdirat mknodat unlinkat renameat linkat symlinkat readlinkat fchmodat fchownat utimensat` |

The `*at()` calls set a per-process base directory (two for `renameat`
and `linkat`) that relative path resolution starts from, then run the
ordinary call, so they share all of its code.

## Dynamic linking

`libc.so` is both the C library and the dynamic linker:
`/lib/ld-kestrel.so.1`, the interpreter that dynamically linked programs
name, is a link to it. `execve` loads the program, then the interpreter
in the highest free gap, and starts the interpreter with the program's
details in the auxiliary vector (`AT_PHDR`, `AT_ENTRY`, `AT_BASE`).

`libc/ldso/dynlink.c` starts in three stages. `_dlstart` finds `_DYNAMIC`
by PC-relative addressing and `__dls1` applies libc.so's relative
relocations without touching any global data. `__dls2` binds libc.so's
remaining relocations against itself, after which the rest of libc
works. Then it loads the program's libraries breadth-first (searching
`LD_LIBRARY_PATH`, `DT_RPATH`/`DT_RUNPATH` with `$ORIGIN`, then `/lib` and
`/usr/lib`), mapping each with `mmap`. It lays out static TLS for every
module present at start-up, relocates the libraries and the program with
the program first in the search order, and rebinds libc.so's data
references, so that a libc variable the program copied with
`R_386_COPY` (such as `environ`) is the one libc itself uses. Then it runs
constructors, dependencies first, and jumps to the program. Binding is
immediate (no lazy PLT resolution). libc.so is linked with
`-Bsymbolic-functions`: its functions cannot be interposed.

`dlopen` loads more libraries the same way; their TLS blocks are made on
first use in each thread (`__tls_get_addr`), so initial-exec TLS in a
library loaded at run time is rejected. `dlclose` never unloads.

The base system (`/bin`, `/sbin`) is linked statically, so it works even
without `/lib`. Ports are linked dynamically by default.

## Ports

Third-party software is cross-compiled against `build/sysroot`, which
`make sysroot` fills with the libc headers, `libc.a`, `libc.so`, `crt0.o`
and `crtdso.o` (each module's `__dso_handle`, for C++ static
destructors). `toolchain/kestrel-cc` wraps clang with the target, the
sysroot and the link line; programs are linked dynamically unless
`-static` is given. Called as `kestrel-c++` it adds libc++'s headers
ahead of libc's and links libc++, libc++abi and libunwind once the
libcxx port has installed them. It reads response files (`@file`) to
tell whether a link makes a library. Empty `libm.a`, `libpthread.a` and
similar archives exist so that link lines written for other systems
still work: everything is in libc.

`ports/lib.sh` runs one port: fetch the archives (`URL`, and `EXTRA` for
more than one), verify their checksums, unpack, apply `patches/*.patch`,
then the port's own `build` and `install` functions, with helpers for
GNU configure, Meson and CMake builds. Everything is installed twice:
into the sysroot, for later ports to build against, and into
`build/ports-root`, which the initrd includes without headers, static
libraries and documentation. Ports that only other ports need
(`BUILD_ONLY=yes`) are left out of the package list in `/var/db/ports`.

Some build steps run tools that ports install, such as GLib's code
generators. The copies in the sysroot are Kestrel programs, so lib.sh
replaces them with links to the build machine's own. It also builds the
caches whose format does not depend on the machine (GSettings schemas,
the MIME database, icon theme caches); the ones that do (gdk-pixbuf's
loader list, Fontconfig's cache) are built by `/etc/rc` at boot.

The desktop ports (`make desktop`) are, in order: the X libraries and the
X server, with Xkestrel, a kdrive server written for Kestrel; GLib, the
C++ runtime and the font and drawing stack (FreeType, HarfBuzz,
Fontconfig, cairo, Pango); D-Bus, ATK and GTK 3 with its image loaders
and icon themes; and XFCE. Their patches are few and small, and each
starts with a note saying why it is needed.

## Testing

[tools/systest.py](../tools/systest.py) boots the system in QEMU with the
serial console on a pipe, and drives it like a user would. It attaches
a scratch disk on each kind of controller (IDE, AHCI, NVMe, legacy and
modern virtio) for `tests/c/disk.c`, which recognises them by a mark in
their first sector, and afterwards checks that the test's writes reached
the disk images. Most checks
run inside the system, from the programs and scripts in `tests/`. Each
one prints TAP-style `ok`/`not ok` lines, which `/test/run` summarises.
