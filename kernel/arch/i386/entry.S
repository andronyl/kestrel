/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Trap entry stubs.  Every vector pushes a uniform frame (see struct
 * trapframe in trap.h) and calls trap().  Vectors for which the CPU does
 * not push an error code push a zero so the layout is the same.
 */
#define KDATA_SEL	0x10

.macro TRAP_NOERR num
	.globl	vector\num
vector\num:
	pushl	$0
	pushl	$\num
	jmp	alltraps
.endm

.macro TRAP_ERR num
	.globl	vector\num
vector\num:
	pushl	$\num
	jmp	alltraps
.endm

	.text
	TRAP_NOERR 0
	TRAP_NOERR 1
	TRAP_NOERR 2
	TRAP_NOERR 3
	TRAP_NOERR 4
	TRAP_NOERR 5
	TRAP_NOERR 6
	TRAP_NOERR 7
	TRAP_ERR 8
	TRAP_NOERR 9
	TRAP_ERR 10
	TRAP_ERR 11
	TRAP_ERR 12
	TRAP_ERR 13
	TRAP_ERR 14
	TRAP_NOERR 15
	TRAP_NOERR 16
	TRAP_ERR 17
	TRAP_NOERR 18
	TRAP_NOERR 19
	TRAP_NOERR 20
	TRAP_ERR 21
	TRAP_NOERR 22
	TRAP_NOERR 23
	TRAP_NOERR 24
	TRAP_NOERR 25
	TRAP_NOERR 26
	TRAP_NOERR 27
	TRAP_NOERR 28
	TRAP_ERR 29
	TRAP_ERR 30
	TRAP_NOERR 31
	TRAP_NOERR 32
	TRAP_NOERR 33
	TRAP_NOERR 34
	TRAP_NOERR 35
	TRAP_NOERR 36
	TRAP_NOERR 37
	TRAP_NOERR 38
	TRAP_NOERR 39
	TRAP_NOERR 40
	TRAP_NOERR 41
	TRAP_NOERR 42
	TRAP_NOERR 43
	TRAP_NOERR 44
	TRAP_NOERR 45
	TRAP_NOERR 46
	TRAP_NOERR 47
	TRAP_NOERR 128

alltraps:
	pushal
	pushl	%ds
	pushl	%es
	pushl	%fs
	pushl	%gs

	movw	$KDATA_SEL, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %fs
	movw	%ax, %gs

	pushl	%esp
	call	trap
	addl	$4, %esp

	/* New processes start here, with a frame prepared by fork(). */
	.globl	trap_return
trap_return:
	popl	%gs
	popl	%fs
	popl	%es
	popl	%ds
	popal
	addl	$8, %esp	/* trapno and error code */
	iret

	.section .rodata
	.align 4
	.globl	trap_vectors
trap_vectors:
	.long	vector0
	.long	vector1
	.long	vector2
	.long	vector3
	.long	vector4
	.long	vector5
	.long	vector6
	.long	vector7
	.long	vector8
	.long	vector9
	.long	vector10
	.long	vector11
	.long	vector12
	.long	vector13
	.long	vector14
	.long	vector15
	.long	vector16
	.long	vector17
	.long	vector18
	.long	vector19
	.long	vector20
	.long	vector21
	.long	vector22
	.long	vector23
	.long	vector24
	.long	vector25
	.long	vector26
	.long	vector27
	.long	vector28
	.long	vector29
	.long	vector30
	.long	vector31
	.long	vector32
	.long	vector33
	.long	vector34
	.long	vector35
	.long	vector36
	.long	vector37
	.long	vector38
	.long	vector39
	.long	vector40
	.long	vector41
	.long	vector42
	.long	vector43
	.long	vector44
	.long	vector45
	.long	vector46
	.long	vector47

	.globl	syscall_vector
syscall_vector:
	.long	vector128
