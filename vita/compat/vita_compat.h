/* Force-included in every Oni file on the Vita. Must come before BFW.h. */
#ifndef VITA_COMPAT_H
#define VITA_COMPAT_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <malloc.h>
char *vita_getenv(const char *name);         /* lines of oni_vita.cfg */
void  xb_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void  vita_yield(void);
extern const char *volatile vita_step;
extern volatile int vita_step_number;
int   xb_file_length(FILE *f, uint32_t *out);
FILE *vita_fopen(const char *path, const char *mode);
#define getenv vita_getenv
#define fopen  vita_fopen
/* there is no console to read these on */
#define fprintf(f, ...) ((f) == stderr ? 0 : (fprintf)((f), __VA_ARGS__))
#define printf(...)     0
void *xb_gl_get_proc_address(const char *name);
int   xb_gl_set_swap_interval(int interval);
void  xb_gl_get_drawable_size(void *w, int *width, int *height);
#define SDL_GL_GetProcAddress  xb_gl_get_proc_address
#define SDL_GL_SetSwapInterval xb_gl_set_swap_interval
#define SDL_GL_GetDrawableSize xb_gl_get_drawable_size
#endif
