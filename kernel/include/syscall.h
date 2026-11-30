/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYSCALL_H
#define _SYSCALL_H

#include <trap.h>

void syscall_dispatch(struct trapframe *tf);

#endif
