/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The math library, built on the x87 FPU.
 *
 * The FPU computes transcendental functions in 80-bit extended precision
 * (fyl2x, f2xm1, fpatan, fsin, ...), which leaves plenty of headroom for
 * correctly rounded double results in all but rare cases.  The core
 * routines work on long double; the double and float versions convert.
 *
 * fsin, fcos and fptan only accept |x| < 2^63 and lose accuracy far from
 * zero; arguments are first reduced modulo 2*pi with fprem1.
 */
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

/* ------------------------------------------------------------ x87 cores */

static long double x87_sqrt(long double x)
{
	__asm__("fsqrt" : "+t"(x));
	return x;
}

static long double x87_rint(long double x)
{
	__asm__("frndint" : "+t"(x));
	return x;
}

/* x * 2^n for integral n held in a long double */
static long double x87_scale(long double x, long double n)
{
	__asm__("fscale" : "+t"(x) : "u"(n));
	return x;
}

/* y * log2(x) */
static long double x87_yl2x(long double y, long double x)
{
	long double r;
	__asm__("fyl2x" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
	return r;
}

/* y * log2(x + 1), for |x| < 1 - sqrt(2)/2 */
static long double x87_yl2xp1(long double y, long double x)
{
	long double r;
	__asm__("fyl2xp1" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
	return r;
}

/* atan(y / x), with the quadrant from the signs */
static long double x87_atan2(long double y, long double x)
{
	long double r;
	__asm__("fpatan" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
	return r;
}

/* IEEE remainder of x / y */
static long double x87_rem(long double x, long double y, bool ieee)
{
	unsigned short sw;

	do {
		if (ieee)
			__asm__("fprem1; fnstsw %1" : "+t"(x), "=a"(sw) : "u"(y));
		else
			__asm__("fprem; fnstsw %1" : "+t"(x), "=a"(sw) : "u"(y));
	} while (sw & 0x400);	/* C2: reduction incomplete */
	return x;
}

static const long double LOG2E = 1.4426950408889634073599246810019L;
static const long double LN2 = 0.6931471805599453094172321214582L;
static const long double LOG10_2 = 0.3010299956639811952137388947245L;
static const long double TWO_PI = 6.283185307179586476925286766559L;

static long double reduce(long double x)
{
	if (x > -TWO_PI && x < TWO_PI)
		return x;
	return x87_rem(x, TWO_PI, true);
}

/* 2^x for any finite x */
static long double exp2l_core(long double x)
{
	long double n = x87_rint(x);
	long double f = x - n;		/* |f| <= 0.5 */
	long double r;

	__asm__("f2xm1" : "=t"(r) : "0"(f));
	return x87_scale(r + 1.0L, n);
}

/* -------------------------------------------------- basic operations */

double fabs(double x) { return __builtin_fabs(x); }
float fabsf(float x) { return __builtin_fabsf(x); }
long double fabsl(long double x) { return __builtin_fabsl(x); }
double copysign(double x, double y) { return __builtin_copysign(x, y); }
float copysignf(float x, float y) { return __builtin_copysignf(x, y); }
long double copysignl(long double x, long double y)
{
	return __builtin_copysignl(x, y);
}
double nan(const char *tag) { (void)tag; return __builtin_nan(""); }

long double sqrtl(long double x)
{
	if (x < 0)
		errno = EDOM;
	return x87_sqrt(x);
}
double sqrt(double x) { return sqrtl(x); }
float sqrtf(float x) { return sqrtl(x); }

double cbrt(double x)
{
	if (x == 0 || isnan(x) || isinf(x))
		return x;
	long double r = exp2l_core(x87_yl2x(1.0L / 3, fabsl(x)));
	/* One Newton step tidies up the last bit. */
	r = r - (r * r * r - fabsl(x)) / (3 * r * r);
	return x < 0 ? -r : r;
}

double hypot(double x, double y)
{
	if (isinf(x) || isinf(y))
		return HUGE_VAL;
	long double a = x, b = y;
	return x87_sqrt(a * a + b * b);	/* no overflow in 80 bits */
}
float hypotf(float x, float y) { return hypot(x, y); }

static long double round_with(long double x, unsigned short mode)
{
	unsigned short cw, ncw;

	__asm__ volatile("fnstcw %0" : "=m"(cw));
	ncw = (cw & ~0x0c00) | mode;
	__asm__ volatile("fldcw %0" : : "m"(ncw));
	x = x87_rint(x);
	__asm__ volatile("fldcw %0" : : "m"(cw));
	return x;
}

#define RC_DOWN	0x0400
#define RC_UP	0x0800
#define RC_ZERO	0x0c00

long double floorl(long double x) { return round_with(x, RC_DOWN); }
long double ceill(long double x) { return round_with(x, RC_UP); }
double floor(double x) { return round_with(x, RC_DOWN); }
double ceil(double x) { return round_with(x, RC_UP); }
double trunc(double x) { return round_with(x, RC_ZERO); }
float floorf(float x) { return round_with(x, RC_DOWN); }
float ceilf(float x) { return round_with(x, RC_UP); }
float truncf(float x) { return round_with(x, RC_ZERO); }

double round(double x)
{
	long double t = round_with(x, RC_ZERO);

	if (fabsl(x - t) >= 0.5L)
		t += x < 0 ? -1 : 1;
	return t;
}
float roundf(float x) { return round(x); }
double rint(double x) { return x87_rint(x); }
double nearbyint(double x) { return x87_rint(x); }
long lround(double x) { return (long)round(x); }
long lroundf(float x) { return (long)round(x); }
long long llround(double x) { return (long long)round(x); }
long lrint(double x) { return (long)x87_rint(x); }
long long llrint(double x) { return (long long)x87_rint(x); }

long double fmodl(long double x, long double y)
{
	if (y == 0 || isinf(x)) {
		errno = EDOM;
		return NAN;
	}
	return x87_rem(x, y, false);
}
double fmod(double x, double y) { return fmodl(x, y); }
float fmodf(float x, float y) { return fmodl(x, y); }
double remainder(double x, double y) { return x87_rem(x, y, true); }

long double modfl(long double x, long double *ip)
{
	long double i = round_with(x, RC_ZERO);

	*ip = i;
	return isinf(x) ? copysignl(0, x) : x - i;
}

double modf(double x, double *ip)
{
	long double i;
	double r = modfl(x, &i);

	*ip = i;
	return r;
}

long double frexpl(long double x, int *e)
{
	if (x == 0 || isnan(x) || isinf(x)) {
		*e = 0;
		return x;
	}
	long double m, ex;
	__asm__("fxtract" : "=t"(m), "=u"(ex) : "0"(x));
	/* fxtract gives m in [1, 2); frexp wants [0.5, 1). */
	*e = (int)ex + 1;
	return m / 2;
}

double frexp(double x, int *e) { return frexpl(x, e); }

long double ldexpl(long double x, int e) { return x87_scale(x, e); }
double ldexp(double x, int e)
{
	long double r = x87_scale(x, e);
	if (isinf(r) && !isinf(x))
		errno = ERANGE;
	return r;
}
double scalbn(double x, int e) { return ldexp(x, e); }
float ldexpf(float x, int e) { return ldexp(x, e); }
float scalbnf(float x, int e) { return ldexp(x, e); }

int ilogb(double x)
{
	int e;

	if (x == 0)
		return INT_MIN;
	if (isnan(x))
		return INT_MIN;
	if (isinf(x))
		return INT_MAX;
	frexpl(x, &e);
	return e - 1;
}

double logb(double x)
{
	if (x == 0) {
		errno = ERANGE;
		return -HUGE_VAL;
	}
	if (isinf(x))
		return HUGE_VAL;
	return ilogb(x);
}

double fmin(double x, double y)
{
	if (isnan(x))
		return y;
	if (isnan(y))
		return x;
	return x < y ? x : y;
}

double fmax(double x, double y)
{
	if (isnan(x))
		return y;
	if (isnan(y))
		return x;
	return x > y ? x : y;
}

float fminf(float x, float y) { return fmin(x, y); }
float fmaxf(float x, float y) { return fmax(x, y); }
double fdim(double x, double y) { return x > y ? x - y : 0; }

/* Exact enough: the 64-bit mantissa holds the product of two doubles. */
double fma(double x, double y, double z)
{
	return (long double)x * y + z;
}

double nextafter(double x, double y)
{
	union { double d; uint64_t u; } v = { x };

	if (isnan(x) || isnan(y))
		return x + y;
	if (x == y)
		return y;
	if (x == 0) {
		v.u = 1;
		return y > 0 ? v.d : -v.d;
	}
	if ((x < y) == (x > 0))
		v.u++;
	else
		v.u--;
	return v.d;
}

/* -------------------------------------------- exponentials and logs */

long double expl(long double x)
{
	if (isnan(x))
		return x;
	if (isinf(x))
		return x > 0 ? x : 0;
	return exp2l_core(x * LOG2E);
}

static double check_range(long double r, double x)
{
	if (isinf(r) && !isinf(x))
		errno = ERANGE;
	else if (r != 0 && fabsl(r) < DBL_MIN)
		errno = ERANGE;
	return r;
}

double exp(double x) { return check_range(expl(x), x); }
float expf(float x) { return expl(x); }

double exp2(double x)
{
	if (isnan(x))
		return x;
	if (isinf(x))
		return x > 0 ? x : 0;
	return check_range(exp2l_core(x), x);
}

double expm1(double x)
{
	if (fabsl(x) < 1e-5L)
		return x + x * x / 2 + (long double)x * x * x / 6;
	return expl(x) - 1;
}

long double logl(long double x)
{
	if (x < 0 || isnan(x)) {
		errno = EDOM;
		return NAN;
	}
	if (x == 0) {
		errno = ERANGE;
		return -HUGE_VALL;
	}
	if (isinf(x))
		return x;
	return x87_yl2x(LN2, x);
}

double log(double x) { return logl(x); }
float logf(float x) { return logl(x); }

double log2(double x)
{
	if (x <= 0 || isnan(x) || isinf(x))
		return logl(x);
	return x87_yl2x(1.0L, x);
}
float log2f(float x) { return log2(x); }

double log10(double x)
{
	if (x <= 0 || isnan(x) || isinf(x))
		return logl(x);
	return x87_yl2x(LOG10_2, x);
}
float log10f(float x) { return log10(x); }

double log1p(double x)
{
	if (x == -1) {
		errno = ERANGE;
		return -HUGE_VAL;
	}
	if (x < -1 || isnan(x)) {
		errno = EDOM;
		return NAN;
	}
	/* fyl2xp1 is accurate only for small |x|. */
	if (fabsl(x) < 0.29L)
		return x87_yl2xp1(LN2, x);
	return logl(1.0L + x);
}

static bool is_integer(long double y)
{
	return round_with(y, RC_ZERO) == y;
}

static bool is_odd_integer(long double y)
{
	return is_integer(y) && fabsl(y) < 18446744073709551616.0L &&
	    (((unsigned long long)fabsl(y)) & 1);
}

long double powl(long double x, long double y)
{
	/* The special cases of C11 F.10.4.4, in order. */
	if (y == 0 || x == 1)
		return 1;
	if (isnan(x) || isnan(y))
		return x + y;
	if (x == 0) {
		if (y < 0) {
			errno = ERANGE;
			return is_odd_integer(y) ? copysignl(HUGE_VALL, x) :
			    HUGE_VALL;
		}
		return is_odd_integer(y) ? x : 0;
	}
	if (isinf(y)) {
		if (x == -1)
			return 1;
		if ((fabsl(x) < 1) == (y < 0))
			return HUGE_VALL;
		return 0;
	}
	if (isinf(x)) {
		if (x < 0 && is_odd_integer(y))
			return y < 0 ? -0.0L : x;
		return y < 0 ? 0 : HUGE_VALL;
	}
	if (x < 0) {
		if (!is_integer(y)) {
			errno = EDOM;
			return NAN;
		}
		long double r = exp2l_core(x87_yl2x(y, -x));
		return is_odd_integer(y) ? -r : r;
	}

	/* Small integer powers by repeated squaring are exact. */
	if (is_integer(y) && fabsl(y) <= 64) {
		long double r = 1, b = x;
		long long n = (long long)fabsl(y);
		for (; n; n >>= 1, b *= b)
			if (n & 1)
				r *= b;
		return y < 0 ? 1 / r : r;
	}
	return exp2l_core(x87_yl2x(y, x));
}

double pow(double x, double y)
{
	long double r = powl(x, y);

	if (isinf(r) && !isinf(x) && !isinf(y))
		errno = ERANGE;
	return r;
}

float powf(float x, float y) { return pow(x, y); }

/* -------------------------------------------------------- trigonometry */

static long double sinl_(long double x)
{
	long double r = reduce(x);
	__asm__("fsin" : "+t"(r));
	return r;
}

static long double cosl_(long double x)
{
	long double r = reduce(x);
	__asm__("fcos" : "+t"(r));
	return r;
}

double sin(double x)
{
	if (isinf(x)) {
		errno = EDOM;
		return NAN;
	}
	return sinl_(x);
}

double cos(double x)
{
	if (isinf(x)) {
		errno = EDOM;
		return NAN;
	}
	return cosl_(x);
}

double tan(double x)
{
	if (isinf(x)) {
		errno = EDOM;
		return NAN;
	}
	long double r = reduce(x), one;
	__asm__("fptan" : "=t"(one), "=u"(r) : "0"(r));
	(void)one;
	return r;
}

float sinf(float x) { return sin(x); }
float cosf(float x) { return cos(x); }
float tanf(float x) { return tan(x); }

double atan2(double y, double x) { return x87_atan2(y, x); }
float atan2f(float y, float x) { return x87_atan2(y, x); }
double atan(double x) { return x87_atan2(x, 1.0L); }
float atanf(float x) { return x87_atan2(x, 1.0L); }

double asin(double x)
{
	if (fabsl(x) > 1) {
		errno = EDOM;
		return NAN;
	}
	return x87_atan2(x, x87_sqrt(1.0L - (long double)x * x));
}

double acos(double x)
{
	if (fabsl(x) > 1) {
		errno = EDOM;
		return NAN;
	}
	return x87_atan2(x87_sqrt(1.0L - (long double)x * x), x);
}

double sinh(double x)
{
	if (fabsl(x) < 1e-5L)
		return x;
	long double e = expl(x);
	return check_range((e - 1 / e) / 2, x);
}

double cosh(double x)
{
	long double e = expl(x);
	return check_range((e + 1 / e) / 2, x);
}

double tanh(double x)
{
	if (fabsl(x) > 22)
		return x > 0 ? 1 : -1;
	if (fabsl(x) < 1e-5L)
		return x;
	long double e = expl(2.0L * x);
	return (e - 1) / (e + 1);
}

double asinh(double x)
{
	long double a = fabsl(x);
	long double r = logl(a + x87_sqrt(a * a + 1));
	return x < 0 ? -r : r;
}

double acosh(double x)
{
	if (x < 1) {
		errno = EDOM;
		return NAN;
	}
	return logl(x + x87_sqrt((long double)x * x - 1));
}

double atanh(double x)
{
	if (fabsl(x) > 1) {
		errno = EDOM;
		return NAN;
	}
	if (fabsl(x) == 1) {
		errno = ERANGE;
		return copysign(HUGE_VAL, x);
	}
	return 0.5L * logl((1.0L + x) / (1.0L - x));
}

/* ------------------------------------------------- special functions */

/* Abramowitz and Stegun 7.1.26 is too coarse; use the series/continued
 * fraction pair, which converges to double precision quickly. */
double erf(double x)
{
	long double a = fabsl(x);

	if (a > 6)
		return x > 0 ? 1 : -1;
	if (a < 2.5L) {
		/* erf(x) = 2/sqrt(pi) * sum (-1)^n x^(2n+1) / (n! (2n+1)) */
		long double term = a, sum = a, x2 = a * a;
		for (int n = 1; n < 120; n++) {
			term *= -x2 / n;
			long double t = term / (2 * n + 1);
			sum += t;
			if (fabsl(t) < 1e-22L * fabsl(sum))
				break;
		}
		long double r = sum * 1.1283791670955125738961589031215L;
		return x < 0 ? -r : r;
	}
	long double r = 1 - erfc(a);
	return x < 0 ? -r : r;
}

double erfc(double x)
{
	if (x < 2.5)
		return 1 - erf(x);
	if (x > 27)
		return 0;
	/* Continued fraction (Lentz) for erfc(x) * sqrt(pi) * exp(x^2). */
	long double a = x, f = a, c = a, d = 0;
	for (int n = 1; n < 200; n++) {
		long double an = n / 2.0L;
		d = a + an * d;
		d = d == 0 ? 1e-300L : 1 / d;
		c = a + an / c;
		long double delta = c * d;
		f *= delta;
		if (fabsl(delta - 1) < 1e-20L)
			break;
	}
	return expl(-a * a) / (f * 1.7724538509055160272981674833411L);
}

/* Lanczos approximation (g = 7, n = 9). */
static const long double lanczos[] = {
	0.99999999999980993227684700473478L, 676.520368121885098567009190444019L,
	-1259.13921672240287047156078755283L, 771.3234287776530788486528258894L,
	-176.61502916214059906584551353914L, 12.507343278686904814458936853L,
	-0.13857109526572011689554707L, 9.984369578019570859563e-6L,
	1.50563273514931155834e-7L,
};

static long double lanczos_sum(long double z)
{
	long double s = lanczos[0];

	for (int i = 1; i < 9; i++)
		s += lanczos[i] / (z + i);
	return s;
}

double tgamma(double x)
{
	if (x == 0) {
		errno = ERANGE;
		return copysign(HUGE_VAL, x);
	}
	if (x < 0 && is_integer(x)) {
		errno = EDOM;
		return NAN;
	}
	if (x < 0.5) {
		/* Reflection: Gamma(x) Gamma(1-x) = pi / sin(pi x) */
		return M_PI / (sin(M_PI * x) * tgamma(1 - x));
	}
	long double z = (long double)x - 1, t = z + 7.5L;
	return check_range(2.5066282746310005024157652848110L *
	    powl(t, z + 0.5L) * expl(-t) * lanczos_sum(z), x);
}

int signgam;

double lgamma(double x)
{
	signgam = 1;
	if (x < 0 && !is_integer(x) && fmod(floor(-x), 2) == 0)
		signgam = -1;	/* Gamma is negative on (-1,0), (-3,-2), ... */
	if (x <= 0 && is_integer(x)) {
		errno = ERANGE;
		return HUGE_VAL;
	}
	if (x < 0.5)
		return logl(M_PI / fabsl(sin(M_PI * x))) - lgamma(1 - x);
	long double z = (long double)x - 1, t = z + 7.5L;
	return 0.91893853320467274178032973640562L + (z + 0.5L) * logl(t) - t +
	    logl(lanczos_sum(z));
}

/* ------------------------------------------------- Bessel functions */

/*
 * J0, J1, Y0 and Y1 use the ascending power series below x = 17 and
 * Hankel's asymptotic expansion above it.  The crossover balances the
 * series' cancellation (which grows with x) against the truncation error
 * of the asymptotic series (about e^-2x): both stay near 1e-13 relative
 * or better, evaluated in extended precision.  Higher orders follow by
 * recurrence, forwards for Y and for J when n < x, and by Miller's
 * backward recurrence for J when n >= x.
 */
#define BESSEL_SWITCH	17.0L
static const long double EULER_GAMMA = 0.57721566490153286060651209008240L;
static const long double TWO_OVER_PI = 0.63661977236758134307553505349006L;
static const long double PI_L = 3.14159265358979323846264338327950L;

/* Hankel's expansion of order nu: P and Q, for x >= BESSEL_SWITCH. */
static void hankel(int nu, long double x, long double *p, long double *q)
{
	long double mu = 4.0L * nu * nu;
	long double term = 1, prev = INFINITY;

	*p = 1;
	*q = 0;
	for (int k = 1; k < 60; k++) {
		term *= (mu - (2.0L * k - 1) * (2.0L * k - 1)) / (k * 8.0L * x);
		long double a = fabsl(term);
		if (a > prev || a < 1e-24L)
			break;	/* asymptotic: stop at the smallest term */
		prev = a;
		/* Even k feed P, odd k feed Q, with alternating signs. */
		long double signed_term = (k / 2) % 2 ? -term : term;
		if (k % 2)
			*q += signed_term;
		else
			*p += signed_term;
	}
}

static long double bessel_asym(int nu, long double x, bool second_kind)
{
	long double p, q;
	long double chi = x - (nu / 2.0L + 0.25L) * PI_L;
	long double s = sinl_(chi), c = cosl_(chi);
	long double scale = x87_sqrt(TWO_OVER_PI / x);

	hankel(nu, x, &p, &q);
	return second_kind ? scale * (p * s + q * c) : scale * (p * c - q * s);
}

/* sum_{k>=0} (-1)^k (x^2/4)^k / (k! (k+n)!), times (x/2)^n: J_n, n = 0, 1 */
static long double bessel_series_j(int n, long double x)
{
	long double y = x * x / 4, term = 1, sum = 1;

	for (int k = 1; k <= n; k++)
		term /= k;
	sum = term;
	for (int k = 1; k < 200; k++) {
		term *= -y / (k * (long double)(k + n));
		sum += term;
		if (fabsl(term) < 1e-22L * fabsl(sum))
			break;
	}
	return n ? sum * x / 2 : sum;
}

static long double j0l(long double x)
{
	x = fabsl(x);
	return x < BESSEL_SWITCH ? bessel_series_j(0, x) :
	    bessel_asym(0, x, false);
}

static long double j1l(long double x)
{
	long double a = fabsl(x);
	long double r = a < BESSEL_SWITCH ? bessel_series_j(1, a) :
	    bessel_asym(1, a, false);
	return x < 0 ? -r : r;
}

/* A&S 9.1.13 */
static long double y0l(long double x)
{
	if (x >= BESSEL_SWITCH)
		return bessel_asym(0, x, true);
	long double y = x * x / 4, term = 1, h = 0, sum = 0;
	for (int k = 1; k < 200; k++) {
		term *= -y / ((long double)k * k);
		h += 1.0L / k;
		long double t = -term * h;
		sum += t;
		if (fabsl(t) < 1e-22L * fabsl(sum))
			break;
	}
	return TWO_OVER_PI * ((logl(x / 2) + EULER_GAMMA) * j0l(x) + sum);
}

/* A&S 9.1.11 with n = 1; psi(1) = -gamma, psi(m+1) = psi(m) + 1/m */
static long double y1l(long double x)
{
	if (x >= BESSEL_SWITCH)
		return bessel_asym(1, x, true);
	long double y = x * x / 4, term = x / 2;	/* (x/2)^(2k+1)/(k!(k+1)!) */
	long double psi_k1 = -EULER_GAMMA;		/* psi(k+1) */
	long double psi_k2 = 1 - EULER_GAMMA;		/* psi(k+2) */
	long double sum = term * (psi_k1 + psi_k2);
	for (int k = 1; k < 200; k++) {
		term *= -y / ((long double)k * (k + 1));
		psi_k1 += 1.0L / k;
		psi_k2 += 1.0L / (k + 1);
		long double t = term * (psi_k1 + psi_k2);
		sum += t;
		if (fabsl(t) < 1e-22L * fabsl(sum))
			break;
	}
	return -TWO_OVER_PI / x + TWO_OVER_PI * logl(x / 2) * j1l(x) -
	    sum / PI_L;
}

static double bessel_y_domain(double x)
{
	if (x < 0 || isnan(x)) {
		errno = EDOM;
		return NAN;
	}
	errno = ERANGE;
	return -HUGE_VAL;	/* x == 0 */
}

double j0(double x) { return isinf(x) ? 0 : j0l(x); }
double j1(double x) { return isinf(x) ? 0 : j1l(x); }

double y0(double x)
{
	if (!(x > 0))
		return bessel_y_domain(x);
	return isinf(x) ? 0 : y0l(x);
}

double y1(double x)
{
	if (!(x > 0))
		return bessel_y_domain(x);
	return isinf(x) ? 0 : y1l(x);
}

double jn(int n, double x)
{
	bool negate = false;

	if (n < 0) {
		n = -n;
		negate = n & 1;	/* J_-n = (-1)^n J_n */
	}
	if (x < 0) {
		x = -x;
		negate ^= n & 1;
	}
	if (n == 0)
		return negate ? -j0(x) : j0(x);
	if (n == 1)
		return negate ? -j1(x) : j1(x);
	if (x == 0 || isinf(x))
		return 0;

	long double r;
	if (n < x) {
		/* Forward recurrence is stable while the order is below x. */
		long double a = j0l(x), b = j1l(x);
		for (int k = 1; k < n; k++) {
			long double c = 2 * k / (long double)x * b - a;
			a = b;
			b = c;
		}
		r = b;
	} else {
		/* Miller: recur downwards from a high order, then normalise
		 * with J0 + 2 J2 + 2 J4 + ... = 1. */
		int start = 2 * ((n + (int)x + 30) / 2);
		long double next = 0, cur = 1e-30L, sum = 0, want = 0;
		for (int k = start; k > 0; k--) {
			long double prev = 2 * k / (long double)x * cur - next;
			next = cur;
			cur = prev;
			if (k - 1 == n)
				want = cur;
			if ((k - 1) % 2 == 0 && k - 1 > 0)
				sum += 2 * cur;
			if (fabsl(cur) > 1e250L) {
				cur *= 1e-250L;
				next *= 1e-250L;
				sum *= 1e-250L;
				want *= 1e-250L;
			}
		}
		sum += cur;	/* J0 term */
		r = want / sum;
	}
	return negate ? -r : r;
}

double yn(int n, double x)
{
	bool negate = false;

	if (!(x > 0))
		return bessel_y_domain(x);
	if (n < 0) {
		n = -n;
		negate = n & 1;
	}
	if (n == 0)
		return y0(x);
	if (isinf(x))
		return 0;
	long double a = y0l(x), b = y1l(x);
	for (int k = 1; k < n && !isinf(b); k++) {
		long double c = 2 * k / (long double)x * b - a;
		a = b;
		b = c;
	}
	if (isinf(b))
		errno = ERANGE;
	return negate ? -b : b;
}

/* The historical name for lgamma(). */
double gamma(double x)
{
	return lgamma(x);
}
