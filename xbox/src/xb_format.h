/* printf and scanf families with floating point support, which nxdk's C library
   does not have (its %f prints nothing, and does not even consume the
   argument). No Xbox dependencies, so that it can be tested on a PC. */
#ifndef XB_FORMAT_H
#define XB_FORMAT_H
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
double xb_strtod(const char *s, char **end);
double xb_atof(const char *s);
int xb_vsnprintf(char *out, size_t n, const char *fmt, va_list ap);
int xb_snprintf(char *out, size_t n, const char *fmt, ...);
int xb_vsprintf(char *out, const char *fmt, va_list ap);
int xb_sprintf(char *out, const char *fmt, ...);
int xb_vfprintf(FILE *f, const char *fmt, va_list ap);
int xb_fprintf(FILE *f, const char *fmt, ...);
int xb_vsscanf(const char *in, const char *fmt, va_list ap);
int xb_sscanf(const char *in, const char *fmt, ...);
#endif
