#include "xb_format.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int is_space(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static int is_digit(int c) { return c >= '0' && c <= '9'; }
static int lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

static double scale10(double v, int e)
{
	static const double p[] = { 1e1, 1e2, 1e4, 1e8, 1e16, 1e32, 1e64, 1e128, 1e256 };
	int i, neg = e < 0;
	double f = 1;
	if (neg) e = -e;
	if (e > 400) e = 400;
	for (i = 0; i < 9 && e; i++, e >>= 1)
		if (e & 1) f *= p[i];
	return neg ? v / f : v * f;
}

/* ---------------------------------------------------------------- input */
double xb_strtod(const char *s, char **end)
{
	const char *p = s, *q;
	uint64_t m = 0;
	int neg = 0, digits = 0, e = 0, any = 0;
	double v;
	while (is_space(*p)) p++;
	if (*p == '+' || *p == '-') neg = *p++ == '-';
	for (; is_digit(*p); p++, any = 1) { if (digits < 18) { m = m * 10 + (*p - '0'); if (m) digits++; } else e++; }
	if (*p == '.') {
		q = p + 1;
		if (any || is_digit(*q)) {
			for (p = q; is_digit(*p); p++, any = 1) if (digits < 18) { m = m * 10 + (*p - '0'); if (m) digits++; e--; }
		}
	}
	if (!any) { if (end) *end = (char *)s; return 0; }
	if (*p == 'e' || *p == 'E') {
		int en = 0, ev = 0;
		q = p + 1;
		if (*q == '+' || *q == '-') en = *q++ == '-';
		if (is_digit(*q)) {
			for (; is_digit(*q); q++) if (ev < 10000) ev = ev * 10 + (*q - '0');
			e += en ? -ev : ev;
			p = q;
		}
	}
	v = m ? scale10((double)m, e) : 0;
	if (end) *end = (char *)p;
	return neg ? -v : v;
}

double xb_atof(const char *s) { return xb_strtod(s, NULL); }

int xb_vsscanf(const char *in, const char *fmt, va_list ap)
{
	const char *s = in;
	int count = 0;

	for (; *fmt; fmt++) {
		int width = 0, skip = 0, size = 0;
		char conv, tmp[64];
		if (is_space(*fmt)) { while (is_space(*s)) s++; continue; }
		if (*fmt != '%') {
			if (*s != *fmt) return (count == 0 && *s == 0) ? EOF : count;
			s++;
			continue;
		}
		fmt++;
		if (*fmt == '%') { while (is_space(*s)) s++; if (*s++ != '%') return count; continue; }
		if (*fmt == '*') { skip = 1; fmt++; }
		while (is_digit(*fmt)) width = width * 10 + (*fmt++ - '0');
		for (;; fmt++) {
			if (*fmt == 'h') size--;
			else if (*fmt == 'l') size++;
			else if (*fmt == 'L') size = 2;
			else if (*fmt != 'z' && *fmt != 't') break;
		}
		conv = *fmt;
		if (!conv) return count;
		if (conv != 'c' && conv != '[' && conv != 'n') while (is_space(*s)) s++;
		if (!*s && conv != 'n') return count ? count : EOF;

		switch (conv) {
		case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
			int base = (conv == 'x' || conv == 'X' || conv == 'p') ? 16 : conv == 'o' ? 8 : conv == 'i' ? 0 : 10;
			char *e;
			int64_t v;
			size_t n = 0, max = (width && width < 63) ? (size_t)width : 63;
			while (n < max && s[n]) { tmp[n] = s[n]; n++; }
			tmp[n] = 0;
			v = (tmp[0] == '-') ? (int64_t)strtoll(tmp, &e, base) : (int64_t)strtoull(tmp, &e, base);
			if (e == tmp) return count;
			s += e - tmp;
			if (skip) break;
			if (size >= 2) *va_arg(ap, int64_t *) = v;
			else if (size == -1) *va_arg(ap, short *) = (short)v;
			else if (size <= -2) *va_arg(ap, signed char *) = (signed char)v;
			else if (size == 1) *va_arg(ap, long *) = (long)v;
			else *va_arg(ap, int *) = (int)v;
			count++;
			break;
		}
		case 'f': case 'F': case 'g': case 'G': case 'e': case 'E': {
			char *e;
			double v;
			size_t n = 0, max = (width && width < 63) ? (size_t)width : 63;
			while (n < max && s[n]) { tmp[n] = s[n]; n++; }
			tmp[n] = 0;
			v = xb_strtod(tmp, &e);
			if (e == tmp) return count;
			s += e - tmp;
			if (skip) break;
			if (size >= 1) *va_arg(ap, double *) = v;
			else *va_arg(ap, float *) = (float)v;
			count++;
			break;
		}
		case 's': {
			char *d = skip ? NULL : va_arg(ap, char *);
			int n = 0;
			while (*s && !is_space(*s) && (!width || n < width)) { if (d) d[n] = *s; s++; n++; }
			if (d) { d[n] = 0; count++; }
			break;
		}
		case 'c': {
			char *d = skip ? NULL : va_arg(ap, char *);
			int n;
			if (!width) width = 1;
			for (n = 0; n < width; n++) { if (!*s) return count ? count : EOF; if (d) d[n] = *s; s++; }
			if (d) count++;
			break;
		}
		case '[': {
			char *d = skip ? NULL : va_arg(ap, char *);
			unsigned char set[256];
			int n = 0, inv = 0;
			memset(set, 0, sizeof(set));
			fmt++;
			if (*fmt == '^') { inv = 1; fmt++; }
			if (*fmt == ']') { set[']'] = 1; fmt++; }
			for (; *fmt && *fmt != ']'; fmt++) {
				if (fmt[1] == '-' && fmt[2] && fmt[2] != ']') {
					int a = (unsigned char)fmt[0], b = (unsigned char)fmt[2];
					for (; a <= b; a++) set[a] = 1;
					fmt += 2;
				} else set[(unsigned char)*fmt] = 1;
			}
			if (!*fmt) return count;
			while (*s && set[(unsigned char)*s] != inv && (!width || n < width)) { if (d) d[n] = *s; s++; n++; }
			if (n == 0) return count;
			if (d) { d[n] = 0; count++; }
			break;
		}
		case 'n':
			if (!skip) *va_arg(ap, int *) = (int)(s - in);
			break;
		default:
			return count;
		}
	}
	return count;
}

int xb_sscanf(const char *in, const char *fmt, ...)
{
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = xb_vsscanf(in, fmt, ap);
	va_end(ap);
	return r;
}

/* --------------------------------------------------------------- output */
typedef struct { char *out; size_t n, len; FILE *f; } Sink;

static void put(Sink *k, char c)
{
	if (k->f) fputc(c, k->f);
	else if (k->len + 1 < k->n) k->out[k->len] = c;
	k->len++;
}

enum { F_LEFT = 1, F_ZERO = 2, F_PLUS = 4, F_SPACE = 8, F_ALT = 16 };

/* prefix is the sign or 0x, body the digits */
static void put_padded(Sink *k, const char *prefix, const char *body, int blen, int flags, int width)
{
	int plen = (int)strlen(prefix), pad = width - plen - blen, i;
	if (!(flags & (F_LEFT | F_ZERO))) for (i = 0; i < pad; i++) put(k, ' ');
	while (*prefix) put(k, *prefix++);
	if ((flags & F_ZERO) && !(flags & F_LEFT)) for (i = 0; i < pad; i++) put(k, '0');
	for (i = 0; i < blen; i++) put(k, body[i]);
	if (flags & F_LEFT) for (i = 0; i < pad; i++) put(k, ' ');
}

/* v >= 0; returns the length */
static int fmt_fixed(char *b, double v, int prec, int alt)
{
	char tmp[40];
	int n = 0, i, extra = 0, tz = 0;
	uint64_t ip, fp = 0, scale = 1;
	if (prec > 60) prec = 60;
	if (prec > 15) { extra = prec - 15; prec = 15; }
	/* beyond 64 bits only the leading digits are meaningful */
	while (v >= 1e18) { v /= 10; tz++; }
	ip = (uint64_t)v;
	if (tz) {
		if (v - (double)ip >= 0.5) ip++;
	} else {
		double scaled, frac = v - (double)ip;
		for (i = 0; i < prec; i++) scale *= 10;
		scaled = frac * (double)scale;
		fp = (uint64_t)scaled;
		scaled -= (double)fp;
		if (scaled > 0.5 || (scaled == 0.5 && ((prec ? fp : ip) & 1))) fp++;
		if (fp >= scale) { fp -= scale; ip++; }
		if (prec == 0) fp = 0;
	}
	i = 0;
	do { tmp[i++] = '0' + (char)(ip % 10); ip /= 10; } while (ip);
	while (i) b[n++] = tmp[--i];
	while (tz--) b[n++] = '0';
	if (prec || alt) b[n++] = '.';
	for (i = prec - 1; i >= 0; i--) { b[n + i] = '0' + (char)(fp % 10); fp /= 10; }
	n += prec;
	while (extra--) b[n++] = '0';
	return n;
}

static int exponent_of(double v)
{
	int e;
	if (v == 0) return 0;
	e = (int)floor(log10(v));
	if (scale10(v, -e) >= 10) e++;
	else if (scale10(v, -e) < 1) e--;
	return e;
}

static int fmt_exp(char *b, double v, int prec, int alt, char ec)
{
	int e = exponent_of(v), n;
	n = fmt_fixed(b, scale10(v, -e), prec, alt);
	if (b[0] == '1' && b[1] == '0') { e++; n = fmt_fixed(b, scale10(v, -e), prec, alt); }
	b[n++] = ec;
	b[n++] = e < 0 ? '-' : '+';
	if (e < 0) e = -e;
	if (e >= 100) { b[n++] = '0' + (char)(e / 100); e %= 100; }
	b[n++] = '0' + (char)(e / 10);
	b[n++] = '0' + (char)(e % 10);
	return n;
}

static int strip_zeros(char *b, int n)
{
	int e = n, i, dot = -1;
	char exp[8];
	for (i = 0; i < n; i++) if (b[i] == '.') dot = i; else if (b[i] == 'e' || b[i] == 'E') { e = i; break; }
	if (dot < 0) return n;
	memcpy(exp, b + e, n - e);
	i = e;
	while (b[i - 1] == '0') i--;
	if (b[i - 1] == '.') i--;
	memcpy(b + i, exp, n - e);
	return i + n - e;
}

static void put_double(Sink *k, double v, char conv, int flags, int width, int prec)
{
	char b[420];
	const char *sign = signbit(v) ? "-" : (flags & F_PLUS) ? "+" : (flags & F_SPACE) ? " " : "";
	int n;
	v = fabs(v);
	if (v != v || v > 1.7976931348623157e308) {
		put_padded(k, sign, v != v ? "nan" : "inf", 3, flags & ~F_ZERO, width);
		return;
	}
	if (prec < 0) prec = 6;
	if (lower(conv) == 'f') {
		n = fmt_fixed(b, v, prec, flags & F_ALT);
	} else if (lower(conv) == 'e') {
		n = fmt_exp(b, v, prec, flags & F_ALT, conv);
	} else {
		int e, i;
		if (prec == 0) prec = 1;
		if (prec > 17) prec = 17;
		/* the exponent after rounding to prec digits */
		n = fmt_exp(b, v, prec - 1, 0, 'e');
		b[n] = 0;
		for (i = 0; b[i] != 'e'; i++) {}
		e = atoi(b + i + 2);
		if (b[i + 1] == '-') e = -e;
		if (e < -4 || e >= prec) { if (conv == 'G') b[i] = 'E'; }
		else n = fmt_fixed(b, v, prec - 1 - e, 0);
		if (!(flags & F_ALT)) n = strip_zeros(b, n);
	}
	put_padded(k, sign, b, n, flags, width);
}

static void format(Sink *k, const char *fmt, va_list ap)
{
	for (; *fmt; fmt++) {
		int flags = 0, width = 0, prec = -1, size = 0;
		char conv;
		if (*fmt != '%') { put(k, *fmt); continue; }
		fmt++;
		for (;; fmt++) {
			if (*fmt == '-') flags |= F_LEFT;
			else if (*fmt == '0') flags |= F_ZERO;
			else if (*fmt == '+') flags |= F_PLUS;
			else if (*fmt == ' ') flags |= F_SPACE;
			else if (*fmt == '#') flags |= F_ALT;
			else break;
		}
		if (*fmt == '*') { width = va_arg(ap, int); fmt++; if (width < 0) { flags |= F_LEFT; width = -width; } }
		else while (is_digit(*fmt)) width = width * 10 + (*fmt++ - '0');
		if (*fmt == '.') {
			prec = 0;
			fmt++;
			if (*fmt == '*') { prec = va_arg(ap, int); fmt++; }
			else while (is_digit(*fmt)) prec = prec * 10 + (*fmt++ - '0');
		}
		for (;; fmt++) {
			if (*fmt == 'h') size--;
			else if (*fmt == 'l') size++;
			else if (*fmt == 'j' || *fmt == 'L') size = 2;
			else if (*fmt == 'z' || *fmt == 't') size = sizeof(size_t) > sizeof(long) ? 2 : 1;
			else break;
		}
		conv = *fmt;
		if (!conv) break;
		switch (conv) {
		case '%': put(k, '%'); break;
		case 'c': { char c = (char)va_arg(ap, int); put_padded(k, "", &c, 1, flags & F_LEFT, width); break; }
		case 's': {
			const char *s = va_arg(ap, const char *);
			int n = 0;
			if (!s) s = "(null)";
			while ((prec < 0 || n < prec) && s[n]) n++;
			put_padded(k, "", s, n, flags & F_LEFT, width);
			break;
		}
		case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
			char b[72], *e = b + sizeof(b), *p = e;
			const char *prefix = "";
			uint64_t v;
			unsigned base = (conv == 'o') ? 8 : (conv == 'x' || conv == 'X' || conv == 'p') ? 16 : 10;
			if (conv == 'p') { v = (uintptr_t)va_arg(ap, void *); prefix = "0x"; }
			else if (conv == 'd' || conv == 'i') {
				int64_t i = size >= 2 ? va_arg(ap, long long) : size == 1 ? va_arg(ap, long) : va_arg(ap, int);
				if (size == -1) i = (short)i; else if (size <= -2) i = (signed char)i;
				if (i < 0) { prefix = "-"; v = 0 - (uint64_t)i; }
				else { v = i; prefix = (flags & F_PLUS) ? "+" : (flags & F_SPACE) ? " " : ""; }
			} else {
				v = size >= 2 ? va_arg(ap, unsigned long long) : size == 1 ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
				if (size == -1) v = (unsigned short)v; else if (size <= -2) v = (unsigned char)v;
				if ((flags & F_ALT) && v && base == 16) prefix = conv == 'X' ? "0X" : "0x";
			}
			if (!(v == 0 && prec == 0))
				do { *--p = (conv == 'X' ? "0123456789ABCDEF" : "0123456789abcdef")[v % base]; v /= base; } while (v);
			while (e - p < prec && p > b) *--p = '0';
			if ((flags & F_ALT) && base == 8 && (p == e || *p != '0')) *--p = '0';
			if (prec >= 0) flags &= ~F_ZERO;
			put_padded(k, prefix, p, (int)(e - p), flags, width);
			break;
		}
		case 'f': case 'F': case 'e': case 'E': case 'g': case 'G':
			put_double(k, va_arg(ap, double), conv, flags, width, prec);
			break;
		case 'n': *va_arg(ap, int *) = (int)k->len; break;
		default: put(k, '%'); put(k, conv); break;
		}
	}
}

int xb_vsnprintf(char *out, size_t n, const char *fmt, va_list ap)
{
	Sink k = { out, n, 0, NULL };
	format(&k, fmt, ap);
	if (n) out[k.len < n ? k.len : n - 1] = 0;
	return (int)k.len;
}
int xb_vsprintf(char *out, const char *fmt, va_list ap) { return xb_vsnprintf(out, (size_t)0x7FFFFFFF, fmt, ap); }
int xb_vfprintf(FILE *f, const char *fmt, va_list ap)
{
	Sink k = { NULL, 0, 0, f };
	if (!f) return -1;
	format(&k, fmt, ap);
	return (int)k.len;
}
#define WRAP(call) va_list ap; int r; va_start(ap, fmt); r = call; va_end(ap); return r
int xb_snprintf(char *out, size_t n, const char *fmt, ...) { WRAP(xb_vsnprintf(out, n, fmt, ap)); }
int xb_sprintf(char *out, const char *fmt, ...) { WRAP(xb_vsprintf(out, fmt, ap)); }
int xb_fprintf(FILE *f, const char *fmt, ...) { WRAP(xb_vfprintf(f, fmt, ap)); }
