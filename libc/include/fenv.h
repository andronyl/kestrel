/* SPDX-License-Identifier: BSD-2-Clause */
/* The floating-point environment (C99), of the x87 FPU. */
#ifndef _FENV_H
#define _FENV_H

#include <bits/cdefs.h>
__BEGIN_DECLS

/* Exception flags, as in the x87 status word. */
#define FE_INVALID	0x01
#define FE_DIVBYZERO	0x04
#define FE_OVERFLOW	0x08
#define FE_UNDERFLOW	0x10
#define FE_INEXACT	0x20
#define FE_ALL_EXCEPT	(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | \
			 FE_UNDERFLOW | FE_INEXACT)

/* Rounding modes, as in the control word's RC field. */
#define FE_TONEAREST	0x000
#define FE_DOWNWARD	0x400
#define FE_UPWARD	0x800
#define FE_TOWARDZERO	0xc00

typedef unsigned short fexcept_t;

/* The layout fnstenv stores. */
typedef struct {
	unsigned short	__control, __unused1;
	unsigned short	__status, __unused2;
	unsigned short	__tags, __unused3;
	unsigned int	__eip;
	unsigned short	__cs, __opcode;
	unsigned int	__data;
	unsigned short	__ds, __unused4;
} fenv_t;

#define FE_DFL_ENV	((const fenv_t *)-1)

int feclearexcept(int excepts);
int fegetexceptflag(fexcept_t *flags, int excepts);
int feraiseexcept(int excepts);
int fesetexceptflag(const fexcept_t *flags, int excepts);
int fetestexcept(int excepts);
int fegetround(void);
int fesetround(int round);
int fegetenv(fenv_t *env);
int feholdexcept(fenv_t *env);
int fesetenv(const fenv_t *env);
int feupdateenv(const fenv_t *env);

__END_DECLS

#endif
