/* Force-included in every Oni file on the PSP. Must come before BFW.h. */
#ifndef PSP_COMPAT_H
#define PSP_COMPAT_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <malloc.h>
#ifndef PSP_KEEP_DOUBLE
#include "psp_math.h"
#endif
char *psp_getenv(const char *name);          /* lines of oni_psp.cfg */
void  xb_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int   xb_file_length(FILE *f, uint32_t *out);
FILE *psp_fopen(const char *path, const char *mode);
#define getenv psp_getenv
#define fopen  psp_fopen
/* the engine prints a lot of diagnostics; the Memory Stick is too slow for it */
#define fprintf(f, ...) ((f) == stderr ? 0 : (fprintf)((f), __VA_ARGS__))
#define printf(...)     0
void *xb_gl_get_proc_address(const char *name);
int   xb_gl_set_swap_interval(int interval);
void  xb_gl_get_drawable_size(void *w, int *width, int *height);
#define SDL_GL_GetProcAddress  xb_gl_get_proc_address
#define SDL_GL_SetSwapInterval xb_gl_set_swap_interval
#define SDL_GL_GetDrawableSize xb_gl_get_drawable_size
#endif
