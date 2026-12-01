/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _STDBOOL_H
#define _STDBOOL_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#ifndef __cplusplus	/* bool, true and false are C++ keywords */
#define bool	_Bool
#define true	1
#define false	0
#endif
#define __bool_true_false_are_defined 1

__END_DECLS

#endif
