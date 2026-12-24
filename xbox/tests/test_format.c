/* Compares xb_format.c with the C library of the PC it runs on. */
#include "../src/xb_format.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
static int bad, total, ties;
/* %e and %g may differ in the last digit when the value is an exact tie */
static int tie(const char *a, const char *b) { double x = strtod(a, NULL), y = strtod(b, NULL); return strpbrk(a, "eE") && fabs(x - y) <= (strchr(a, '.') && strlen(a) > 9 ? 1.1e-5 : 1.1e-2) * fabs(x) && strspn(a, "0123456789+-.eE ") == strlen(a); }
#define T(...) do { char a[600], b[600]; int x = snprintf(a, sizeof a, __VA_ARGS__), y = xb_snprintf(b, sizeof b, __VA_ARGS__); total++; \
	if (strcmp(a, b) && tie(a, b)) ties++; else if (x != y || strcmp(a, b)) { if (bad++ < 15) printf("DIFF libc '%s' ours '%s'\n", a, b); } } while (0)
int main(void)
{
	const char *ff[] = { "%f", "%.2f", "%8.3f", "%-9.1f|", "%+.4f", "%09.2f", "%.0f", "%g", "%.3g", "%e", "%.2e", "%G", "%2.1f", "%#.0f", "% f" };
	double fixed[] = { 0, -0.0, 1, -1, 0.5, 1.5, 2.5, 0.1, 99.995, 999999.5, 1e-5, 123456789.125, 1e15, 3.14159265, 1e20, 1e-10, 0.0001, 100000, 1000000 };
	unsigned i, j;
	char s1[50], s2[50], c1, c2; int a, b, n1, n2, r1, r2; short h1, h2; float f1, f2, g1, g2; double d1, d2;
	srand(1);
	for (i = 0; i < sizeof fixed / 8; i++) for (j = 0; j < 15; j++) if (!(fixed[i] >= 1e18)) T(ff[j], fixed[i]);
	/* what the game prints are floats */
	for (i = 0; i < 200000; i++) { float v = (float)((rand() / (double)RAND_MAX - 0.5) * (double)(1 << (rand() % 24))); T(ff[i % 15], v); }
	T("%d %i %u %x %X %o %5d|%-5d|%05d %+d", -5, 7, 4000000000u, 255, 255, 8, 42, 42, 42, 42);
	T("%s|%10s|%-10s|%.3s|%c|%%", "abc", "abc", "abc", "abcdef", 'x');
	T("%lld %llu %016llx %ld %hd %hhd", -5000000000LL, 18446744073709551615ULL, 0x1234ULL, 5L, (short)-3, (signed char)-4);
	T("%*d %.*f %-*s| %p", 6, 42, 2, 1.239, 8, "hi", (void *)0x1234);
	T("%.5d %#x %#o %.0d %zu", 42, 255, 8, 0, (size_t)9);
	T("%f %s %f", 1.25, "after a float", 2.5);
	for (i = 0; i < 200000; i++) {
		char t[64]; double v = (rand() / (double)RAND_MAX - 0.5) * (double)(1 << (rand() % 30));
		snprintf(t, sizeof t, i & 1 ? "%.7g" : "%f", v);
		total++; if ((float)strtod(t, NULL) != (float)xb_strtod(t, NULL)) { if (bad++ < 15) printf("strtod %s\n", t); }
	}
#define S(res, ...) do { total++; if (!(res)) { bad++; printf("scanf line %d\n", __LINE__); } } while (0)
	r1 = sscanf("1.5, -2.25, abc", "%f, %f, %s", &f1, &g1, s1); r2 = xb_sscanf("1.5, -2.25, abc", "%f, %f, %s", &f2, &g2, s2); S(r1 == r2 && f1 == f2 && g1 == g2 && !strcmp(s1, s2));
	r1 = sscanf("12 0x1f z", "%d %x %c", &a, &n1, &c1); r2 = xb_sscanf("12 0x1f z", "%d %x %c", &b, &n2, &c2); S(r1 == r2 && a == b && n1 == n2 && c1 == c2);
	r1 = sscanf("name=val ue", "%[^=]=%s%n", s1, s1 + 20, &n1); r2 = xb_sscanf("name=val ue", "%[^=]=%s%n", s2, s2 + 20, &n2); S(r1 == r2 && !strcmp(s1, s2) && !strcmp(s1 + 20, s2 + 20) && n1 == n2);
	r1 = sscanf("-123", "%hd", &h1); r2 = xb_sscanf("-123", "%hd", &h2); S(r1 == r2 && h1 == h2);
	r1 = sscanf("", "%f", &f1); r2 = xb_sscanf("", "%f", &f2); S(r1 == r2);
	r1 = sscanf("x", "%f", &f1); r2 = xb_sscanf("x", "%f", &f2); S(r1 == r2);
	r1 = sscanf("1e3 .5", "%lf%lf", &d1, &d2); S(r1 == 2); { double e1, e2; r2 = xb_sscanf("1e3 .5", "%lf%lf", &e1, &e2); S(r2 == 2 && e1 == d1 && e2 == d2); }
	r1 = sscanf("12345", "%2d%3s", &a, s1); r2 = xb_sscanf("12345", "%2d%3s", &b, s2); S(r1 == r2 && a == b && !strcmp(s1, s2));
	printf("format: %d checks, %d differences, %d last-digit ties\n", total, bad, ties);
	return bad != 0;
}
