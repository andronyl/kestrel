/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Process entry point.  The kernel leaves %esp pointing at argc, followed
 * by the argv and envp vectors (System V i386 ABI).
 */
	.text
	.globl	_start
	.type	_start, @function
_start:
	xorl	%ebp, %ebp
	movl	%esp, %eax
	andl	$-16, %esp
	subl	$12, %esp
	pushl	%eax
	call	__libc_start
	hlt
	.size	_start, . - _start
