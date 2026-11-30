/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * void swtch(struct context **save, struct context *load);
 *
 * Save the callee-saved registers on the current stack, store the
 * resulting stack pointer in *save, then switch to the stack 'load' and
 * restore its registers.  The return address pushed by our caller forms
 * the eip slot of struct context.
 */
	.text
	.globl	swtch
swtch:
	movl	4(%esp), %eax
	movl	8(%esp), %edx

	pushl	%ebp
	pushl	%ebx
	pushl	%esi
	pushl	%edi

	movl	%esp, (%eax)
	movl	%edx, %esp

	popl	%edi
	popl	%esi
	popl	%ebx
	popl	%ebp
	ret
