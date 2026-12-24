/* The PSP's processor only knows single precision; doubles are done in software
   and take about a hundred times as long. So the engine gets by without them,
   and the common functions use the hardware. */
#ifndef PSP_MATH_H
#define PSP_MATH_H
#include <math.h>
#include <float.h>
#include <time.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

static inline float psp_sqrtf(float x) { float r; __asm__ ("sqrt.s %0, %1" : "=f"(r) : "f"(x)); return r; }
static inline float psp_absf(float x) { return __builtin_fabsf(x); }
static inline float psp_sinf(float x)
{
	float r;
	__asm__ volatile (
		"mfc1 $8, %1\n\t"
		"mtv $8, s000\n\t"
		"vcst.s s001, VFPU_2_PI\n\t"
		"vmul.s s000, s000, s001\n\t"
		"vsin.s s000, s000\n\t"
		"mfv $8, s000\n\t"
		"mtc1 $8, %0\n\t"
		"nop" : "=f"(r) : "f"(x) : "$8");
	return r;
}
static inline float psp_cosf(float x)
{
	float r;
	__asm__ volatile (
		"mfc1 $8, %1\n\t"
		"mtv $8, s000\n\t"
		"vcst.s s001, VFPU_2_PI\n\t"
		"vmul.s s000, s000, s001\n\t"
		"vcos.s s000, s000\n\t"
		"mfv $8, s000\n\t"
		"mtc1 $8, %0\n\t"
		"nop" : "=f"(r) : "f"(x) : "$8");
	return r;
}
static inline float psp_modff(float x, float *whole) { float w = (float)(int)x; *whole = w; return x - w; }

#undef sqrt
#undef fabs
#undef isnan
#define sqrt(x)     psp_sqrtf(x)
#define sqrtf(x)    psp_sqrtf(x)
#define fabs(x)     psp_absf(x)
#define sin(x)      psp_sinf(x)
#define cos(x)      psp_cosf(x)
#define sinf(x)     psp_sinf(x)
#define cosf(x)     psp_cosf(x)
#define tan(x)      tanf(x)
#define asin(x)     asinf(x)
#define acos(x)     acosf(x)
#define atan(x)     atanf(x)
#define atan2(y, x) atan2f(y, x)
#define floor(x)    floorf(x)
#define ceil(x)     ceilf(x)
#define pow(x, y)   powf(x, y)
#define exp(x)      expf(x)
#define log(x)      logf(x)
#define fmod(x, y)  fmodf(x, y)
#define modf(x, p)  psp_modff(x, p)
#define atof(s)     strtof(s, NULL)
#define double      float
#endif
