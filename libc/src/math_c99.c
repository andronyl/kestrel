/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The rest of C99's <math.h>: the float and long double versions that
 * math.c does not have its own code for.  They compute in double (in
 * long double for fma), which is exact enough for float; for long double
 * they give a double's precision.
 */
#include <limits.h>
#include <math.h>

/* remquo: the remainder, and the low bits of the quotient with its sign. */
double remquo(double x, double y, int *quo)
{
	double r = remainder(x, y);
	double q = rint((x - r) / y);

	*quo = (int)fmod(fabs(q), 128.0) * (q < 0 ? -1 : 1);
	return r;
}

double scalbln(double x, long e)
{
	if (e > INT_MAX)
		e = INT_MAX;
	else if (e < INT_MIN)
		e = INT_MIN;
	return scalbn(x, (int)e);
}

double nexttoward(double x, long double y)
{
	if (x == y)
		return y;
	return nextafter(x, x < y ? INFINITY : -INFINITY);
}

float acosf(float x) { return acos(x); }
long double acosl(long double x) { return acos(x); }
float asinf(float x) { return asin(x); }
long double asinl(long double x) { return asin(x); }
long double atanl(long double x) { return atan(x); }
long double atan2l(long double x, long double y) { return atan2(x, y); }
long double cosl(long double x) { return cos(x); }
long double sinl(long double x) { return sin(x); }
long double tanl(long double x) { return tan(x); }
float acoshf(float x) { return acosh(x); }
long double acoshl(long double x) { return acosh(x); }
float asinhf(float x) { return asinh(x); }
long double asinhl(long double x) { return asinh(x); }
float atanhf(float x) { return atanh(x); }
long double atanhl(long double x) { return atanh(x); }
float coshf(float x) { return cosh(x); }
long double coshl(long double x) { return cosh(x); }
float sinhf(float x) { return sinh(x); }
long double sinhl(long double x) { return sinh(x); }
float tanhf(float x) { return tanh(x); }
long double tanhl(long double x) { return tanh(x); }
float exp2f(float x) { return exp2(x); }
long double exp2l(long double x) { return exp2(x); }
float expm1f(float x) { return expm1(x); }
long double expm1l(long double x) { return expm1(x); }
float frexpf(float x, int *e) { return frexp(x, e); }
int ilogbf(float x) { return ilogb(x); }
int ilogbl(long double x) { return ilogb(x); }
long double log10l(long double x) { return log10(x); }
float log1pf(float x) { return log1p(x); }
long double log1pl(long double x) { return log1p(x); }
long double log2l(long double x) { return log2(x); }
float logbf(float x) { return logb(x); }
long double logbl(long double x) { return logb(x); }
float modff(float x, float *ip)
{
	double i, r = modf(x, &i);

	*ip = i;
	return r;
}
long double scalbnl(long double x, int e) { return ldexpl(x, e); }
float scalblnf(float x, long e) { return scalbln(x, e); }
long double scalblnl(long double x, long e) { return scalbln(x, e); }
float cbrtf(float x) { return cbrt(x); }
long double cbrtl(long double x) { return cbrt(x); }
long double hypotl(long double x, long double y) { return hypot(x, y); }
float erff(float x) { return erf(x); }
long double erfl(long double x) { return erf(x); }
float erfcf(float x) { return erfc(x); }
long double erfcl(long double x) { return erfc(x); }
float lgammaf(float x) { return lgamma(x); }
long double lgammal(long double x) { return lgamma(x); }
float tgammaf(float x) { return tgamma(x); }
long double tgammal(long double x) { return tgamma(x); }
float nearbyintf(float x) { return nearbyint(x); }
long double nearbyintl(long double x) { return nearbyint(x); }
float rintf(float x) { return rint(x); }
long double rintl(long double x) { return rint(x); }
long lrintf(float x) { return lrint(x); }
long lrintl(long double x) { return lrint(x); }
long long llrintf(float x) { return llrint(x); }
long long llrintl(long double x) { return llrint(x); }
long double roundl(long double x) { return round(x); }
long lroundl(long double x) { return lround(x); }
long long llroundf(float x) { return llround(x); }
long long llroundl(long double x) { return llround(x); }
long double truncl(long double x) { return trunc(x); }
float remainderf(float x, float y) { return remainder(x, y); }
long double remainderl(long double x, long double y) { return remainder(x, y); }
float remquof(float x, float y, int *q) { return remquo(x, y, q); }
long double remquol(long double x, long double y, int *q) { return remquo(x, y, q); }
float nanf(const char *tag) { return nan(tag); }
long double nanl(const char *tag) { return nan(tag); }
float nextafterf(float x, float y) { return nextafter(x, y); }
long double nextafterl(long double x, long double y) { return nextafter(x, y); }
float nexttowardf(float x, long double y) { return nextafterf(x, y); }
long double nexttowardl(long double x, long double y) { return nextafterl(x, y); }
float fdimf(float x, float y) { return fdim(x, y); }
long double fdiml(long double x, long double y) { return fdim(x, y); }
long double fmaxl(long double x, long double y) { return fmax(x, y); }
long double fminl(long double x, long double y) { return fmin(x, y); }
float fmaf(float x, float y, float z) { return (long double)x * y + z; }
long double fmal(long double x, long double y, long double z) { return (long double)x * y + z; }
