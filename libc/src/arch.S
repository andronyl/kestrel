/* SPDX-License-Identifier: BSD-2-Clause */
#include <abi/syscall.h>

	.text

/*
 * Signal handlers return here (the kernel pushes this address as their
 * return address); sigreturn() restores the interrupted context.
 */
	.globl	__restore_rt
	.type	__restore_rt, @function
__restore_rt:
	movl	$SYS_sigreturn, %eax
	int	$0x80
	hlt
	.size	__restore_rt, . - __restore_rt

/* int setjmp(jmp_buf env): saves ebx, esi, edi, ebp, esp, eip. */
	.globl	setjmp, _setjmp
	.type	setjmp, @function
setjmp:
_setjmp:
	movl	4(%esp), %eax
	movl	%ebx, 0(%eax)
	movl	%esi, 4(%eax)
	movl	%edi, 8(%eax)
	movl	%ebp, 12(%eax)
	leal	4(%esp), %ecx		/* esp as it will be after we return */
	movl	%ecx, 16(%eax)
	movl	(%esp), %ecx		/* return address */
	movl	%ecx, 20(%eax)
	xorl	%eax, %eax
	ret
	.size	setjmp, . - setjmp

/* void longjmp(jmp_buf env, int val) */
	.globl	longjmp, _longjmp
	.type	longjmp, @function
longjmp:
_longjmp:
	movl	4(%esp), %edx
	movl	8(%esp), %eax
	testl	%eax, %eax
	jnz	1f
	incl	%eax			/* longjmp(env, 0) returns 1 */
1:
	movl	0(%edx), %ebx
	movl	4(%edx), %esi
	movl	8(%edx), %edi
	movl	12(%edx), %ebp
	movl	16(%edx), %esp
	jmp	*20(%edx)
	.size	longjmp, . - longjmp

/*
 * int sigsetjmp(sigjmp_buf env, int savemask)
 *
 * The register save must happen in the caller's frame, so do it here and
 * tail-call the C helper to record the signal mask.  The helper's return
 * value (0) becomes ours; siglongjmp() resumes after the jmp with %eax
 * set to its argument, which skips the helper.
 */
	.globl	sigsetjmp
	.type	sigsetjmp, @function
sigsetjmp:
	movl	4(%esp), %eax
	movl	%ebx, 0(%eax)
	movl	%esi, 4(%eax)
	movl	%edi, 8(%eax)
	movl	%ebp, 12(%eax)
	leal	4(%esp), %ecx
	movl	%ecx, 16(%eax)
	movl	(%esp), %ecx
	movl	%ecx, 20(%eax)
	jmp	__sigsetjmp_save
	.size	sigsetjmp, . - sigsetjmp

/*
 * long __syscall6(long n, long a, long b, long c, long d, long e, long f)
 * The sixth argument goes in %ebp, which C code cannot easily give up.
 */
	.globl	__syscall6
	.type	__syscall6, @function
__syscall6:
	pushl	%ebp
	pushl	%edi
	pushl	%esi
	pushl	%ebx
	movl	20(%esp), %eax
	movl	24(%esp), %ebx
	movl	28(%esp), %ecx
	movl	32(%esp), %edx
	movl	36(%esp), %esi
	movl	40(%esp), %edi
	movl	44(%esp), %ebp
	int	$0x80
	popl	%ebx
	popl	%esi
	popl	%edi
	popl	%ebp
	ret
	.size	__syscall6, . - __syscall6

/*
 * int __thread_spawn(void *stack, struct __pthread *tp, volatile int *exit)
 * Start a thread.  The new thread comes back from the system call on its
 * own stack with %eax = 0, and runs __thread_main(); the caller gets the
 * thread id, or a negated errno.
 */
	.globl	__thread_spawn
	.type	__thread_spawn, @function
__thread_spawn:
	pushl	%ebx
	movl	8(%esp), %ebx
	movl	12(%esp), %ecx
	movl	16(%esp), %edx
	movl	$SYS_thread_create, %eax
	int	$0x80
	testl	%eax, %eax
	jnz	1f
	xorl	%ebp, %ebp
	call	__thread_main
	hlt
1:	popl	%ebx
	ret
	.size	__thread_spawn, . - __thread_spawn

/*
 * void *___tls_get_addr(struct tls_index *ti)  -- argument in %eax
 * The i386 GNU TLS dialect's entry point, used by general-dynamic code.
 */
	.globl	___tls_get_addr
	.type	___tls_get_addr, @function
___tls_get_addr:
	pushl	%eax
	call	__tls_get_addr
	addl	$4, %esp
	ret
	.size	___tls_get_addr, . - ___tls_get_addr
