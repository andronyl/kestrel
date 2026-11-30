/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Entry point of the dynamic linker (libc.so run as a program
 * interpreter).  Nothing in libc.so is relocated yet, so find _DYNAMIC
 * PC-relatively and hand it to __dls1(), which applies the relative
 * relocations without using any global data.
 */
	.text
	.globl	_dlstart
	.hidden	_dlstart
	.type	_dlstart, @function
_dlstart:
	xorl	%ebp, %ebp
	movl	%esp, %eax		/* argc, argv, envp, auxv */
	call	1f
1:	popl	%ecx
	addl	$_DYNAMIC - 1b, %ecx
	andl	$-16, %esp
	subl	$8, %esp
	pushl	%ecx
	pushl	%eax
	call	__dls1
	hlt
	.size	_dlstart, . - _dlstart

/* _Noreturn void __dl_jump(uintptr_t *sp, uintptr_t entry) */
	.globl	__dl_jump
	.hidden	__dl_jump
	.type	__dl_jump, @function
__dl_jump:
	movl	8(%esp), %eax
	movl	4(%esp), %esp
	xorl	%edx, %edx		/* no rtld finaliser for _start */
	jmp	*%eax
	.size	__dl_jump, . - __dl_jump
