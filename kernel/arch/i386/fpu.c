/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * x87 FPU context.  The kernel is built without floating point, so the
 * FPU registers always hold the state of the current process.  The
 * scheduler saves it when a process stops running and restores it when it
 * runs again; this is cheap enough (108 bytes) not to bother being lazy.
 */
#include <proc.h>
#include <x86.h>

#define CR0_MP	0x00000002
#define CR0_EM	0x00000004
#define CR0_TS	0x00000008
#define CR0_NE	0x00000020

static uint8_t initial_state[FPU_STATE_SIZE] __attribute__((aligned(16)));

static inline void fnsave(uint8_t *buf)
{
	__asm__ volatile("fnsave %0" : "=m"(*(uint8_t (*)[FPU_STATE_SIZE])buf));
}

static inline void frstor(const uint8_t *buf)
{
	__asm__ volatile("frstor %0"
	    : : "m"(*(const uint8_t (*)[FPU_STATE_SIZE])buf));
}

void fpu_init(void)
{
	uint32_t cr0 = read_cr0();

	cr0 &= ~(CR0_EM | CR0_TS);
	cr0 |= CR0_MP | CR0_NE;
	write_cr0(cr0);
	__asm__ volatile("fninit");
	fnsave(initial_state);
}

void fpu_save(struct proc *p)
{
	fnsave(p->fpu);
}

void fpu_restore(struct proc *p)
{
	frstor(p->fpu);
}

/* Give p a freshly initialised FPU; if p is running, load it now. */
void fpu_reset(struct proc *p)
{
	memcpy(p->fpu, initial_state, FPU_STATE_SIZE);
	if (p == current)
		frstor(p->fpu);
}

/* Copy the live FPU state of the current process into child. */
void fpu_fork(struct proc *child)
{
	fnsave(child->fpu);	/* fnsave also reinitialises the FPU... */
	frstor(child->fpu);	/* ...so put the state back. */
}
