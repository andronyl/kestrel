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
    0xBF7F0000  stack limit (8 MiB below the stack top)
    0xBFFF0000  stack top, demand-zero, grows down
    0xC0000000  kernel: physical memory mapped linearly, up to 896 MiB

The kernel half of every page directory is copied from one master
directory built at boot from 4 MiB pages. Since the kernel never adds
mappings later, the copies never need to be synchronised.

Physical frames have an 8-bit reference count (`mm/pmm.c`). `fork` makes
every writable page read-only and marks it with a software PTE bit,
`PTE_COW`, in both parent and child. The first write faults, and
`as_fault()` either takes the page over (refcount 1) or copies it. The same
function supplies zero-filled pages for the heap and stack on first touch.

The kernel validates user pointers before touching them
(`mm/uaccess.c`). A range check walks the page tables and resolves any
copy-on-write or demand-zero pages in the range. The kernel is not
preemptible and processes are single-threaded, so a range that has been
checked stays valid for the rest of the system call. The kernel can
therefore copy to and from user memory with plain `memcpy`, without fault
recovery.

The kernel heap is one physically contiguous region (a quarter of RAM,
between 4 and 64 MiB) managed by a boundary-tag allocator with immediate
coalescing. tmpfs file data lives there too.

## Processes and scheduling

`struct proc` (`kernel/include/proc.h`) sits in a fixed table of 64
slots. Each process has a 16 KiB kernel stack. A trap from user mode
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
| devfs (`fs/devfs.c`) | `/dev`: `null`, `zero`, `full`, `random`, `urandom`, `tty`, `console`, and `fd` (a link to `/proc/self/fd`). |
| procfs (`fs/procfs.c`) | `/proc`: `uptime`, `meminfo`, `mounts`, `self`, and per process `stat`, `exe` and `fd/`. |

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

Job control follows XCU 2.11. The first terminal a session leader opens
(without `O_NOCTTY`) becomes its controlling terminal. A background
process that reads it gets `SIGTTIN`; one that writes to it gets
`SIGTTOU` if `TOSTOP` is set. When the controlling process exits, the
foreground group gets `SIGHUP`.

## System calls

Calls use `int $0x80`: the number goes in `%eax` and up to five arguments
in `%ebx`, `%ecx`, `%edx`, `%esi`, `%edi`. Results in `[-4095, -1]` are
negated errno values. The numbers are in `include/abi/syscall.h`.

| | |
|---|---|
| Processes | `exit fork execve waitpid getpid getppid brk times uname sched_yield` |
| Limits | `getrlimit setrlimit getrusage` |
| Identity | `getuid geteuid getgid getegid setuid setgid setreuid setregid` |
| Jobs | `setpgid getpgid setsid getsid` |
| Signals | `kill sigaction sigprocmask sigpending sigsuspend sigreturn pause alarm` |
| Time | `nanosleep clock_gettime` |
| Files | `open close read write lseek dup dup2 pipe fcntl ioctl ftruncate truncate poll statvfs fstatvfs` |
| Metadata | `stat lstat fstat chmod fchmod chown fchown utimens access umask` |
| Namespace | `mkdir rmdir mknod unlink link symlink readlink rename getdents chdir fchdir getcwd` |
| Relative | `openat fstatat faccessat mkdirat mknodat unlinkat renameat linkat symlinkat readlinkat fchmodat fchownat utimensat` |

The `*at()` calls set a per-process base directory (two for `renameat`
and `linkat`) that relative path resolution starts from, then run the
ordinary call, so they share all of its code.

## Ports

Third-party software is cross-compiled against `build/sysroot`, which
`make sysroot` fills with the libc headers and archive. `toolchain/kestrel-cc`
wraps clang with the target, the sysroot and the static link line, and
drops flags that make no sense here (`-pthread`, `-ldl`, `-rdynamic`).
Empty `libm.a`, `libpthread.a` and similar archives exist so that link
lines written for other systems still work: everything is in `libc.a`.

`ports/lib.sh` runs one port: fetch, verify the checksum, unpack, apply
`patches/*.patch`, then the port's own `build` and `install` functions.
Programs are installed into `build/ports-root`, which the initrd
includes. Libraries that only other ports need (`BUILD_ONLY=yes`) go into
the sysroot instead.

## Testing

[tools/systest.py](../tools/systest.py) boots the system in QEMU with the
serial console on a pipe, and drives it like a user would. Most checks
run inside the system, from the programs and scripts in `tests/`. Each
one prints TAP-style `ok`/`not ok` lines, which `/test/run` summarises.
