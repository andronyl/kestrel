/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Program entry point.  The kernel (or the dynamic linker) leaves %esp
 * pointing at argc, followed by the argv and envp vectors and the
 * auxiliary vector (System V i386 ABI).  main is passed explicitly so
 * that a C library in a shared object need not look it up.
 */
	.text
	.globl	_start
	.type	_start, @function
_start:
	xorl	%ebp, %ebp
	movl	%esp, %eax
	andl	$-16, %esp
	subl	$8, %esp
	pushl	$main
	pushl	%eax
	call	__libc_start
	hlt
	.size	_start, . - _start
