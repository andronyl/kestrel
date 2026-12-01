/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The floating-point environment.  Kestrel's C code does its floating
 * point on the x87 FPU, so that is the environment: the exception flags
 * are in its status word and the rounding mode in its control word.
 */
#include <fenv.h>

static unsigned short status_word(void)
{
	unsigned short sw;

	__asm__ volatile("fnstsw %0" : "=am"(sw));
	return sw;
}

static unsigned short control_word(void)
{
	unsigned short cw;

	__asm__ volatile("fnstcw %0" : "=m"(cw));
	return cw;
}

int feclearexcept(int excepts)
{
	fenv_t env;

	/* The status word can only be written through the environment. */
	__asm__ volatile("fnstenv %0" : "=m"(env));
	env.__status &= ~(excepts & FE_ALL_EXCEPT);
	__asm__ volatile("fldenv %0" : : "m"(env));
	return 0;
}

int fetestexcept(int excepts)
{
	return status_word() & excepts & FE_ALL_EXCEPT;
}

int fegetexceptflag(fexcept_t *flags, int excepts)
{
	*flags = status_word() & excepts & FE_ALL_EXCEPT;
	return 0;
}

int fesetexceptflag(const fexcept_t *flags, int excepts)
{
	fenv_t env;

	excepts &= FE_ALL_EXCEPT;
	__asm__ volatile("fnstenv %0" : "=m"(env));
	env.__status = (env.__status & ~excepts) | (*flags & excepts);
	__asm__ volatile("fldenv %0" : : "m"(env));
	return 0;
}

/* Set the flags, then make the FPU deliver any unmasked exception. */
int feraiseexcept(int excepts)
{
	fexcept_t flags = excepts & FE_ALL_EXCEPT;

	fesetexceptflag(&flags, flags);
	__asm__ volatile("fwait");
	return 0;
}

int fegetround(void)
{
	return control_word() & 0xc00;
}

int fesetround(int round)
{
	unsigned short cw;

	if (round & ~0xc00)
		return -1;
	cw = (control_word() & ~0xc00) | round;
	__asm__ volatile("fldcw %0" : : "m"(cw));
	return 0;
}

int fegetenv(fenv_t *env)
{
	__asm__ volatile("fnstenv %0" : "=m"(*env));
	/* fnstenv masks all exceptions as a side effect: undo that. */
	__asm__ volatile("fldcw %0" : : "m"(env->__control));
	return 0;
}

/* Save the environment, then clear the flags and mask every exception. */
int feholdexcept(fenv_t *env)
{
	fenv_t e;

	fegetenv(env);
	e = *env;
	e.__status &= ~FE_ALL_EXCEPT;
	e.__control |= FE_ALL_EXCEPT;
	__asm__ volatile("fldenv %0" : : "m"(e));
	return 0;
}

int fesetenv(const fenv_t *env)
{
	if (env == FE_DFL_ENV) {
		__asm__ volatile("fninit");
		return 0;
	}
	__asm__ volatile("fldenv %0" : : "m"(*env));
	return 0;
}

/* Install env, then raise the exceptions that were already flagged. */
int feupdateenv(const fenv_t *env)
{
	int raised = fetestexcept(FE_ALL_EXCEPT);

	fesetenv(env);
	feraiseexcept(raised);
	return 0;
}
