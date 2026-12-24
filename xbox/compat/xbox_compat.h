/* Force-included in every Oni file on Xbox. Must come before BFW.h. */
#ifndef XBOX_COMPAT_H
#define XBOX_COMPAT_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef __ASSEMBLER__
/* All engine file access goes through here: it turns the engine's '/' relative
   paths into Xbox drive paths and sends writes to the hard disk. */
FILE *xb_fopen(const char *path, const char *mode);
int   xb_remove(const char *path);
int   xb_rename(const char *from, const char *to);
char *xb_getenv(const char *name);
void  xb_log(const char *fmt, ...);
int   xb_file_length(FILE *f, uint32_t *out);
int   xb_resolve_existing(const char *path, char *out, unsigned n);
/* nxdk has a unistd.h, but it is empty */
#define F_OK 0
#define W_OK 2
#define R_OK 4
int   access(const char *path, int mode);
int   rmdir(const char *path);
#define fopen  xb_fopen
#define remove xb_remove
#define rename xb_rename
#define getenv xb_getenv
/* these exist in SDL2.lib, but pbGL owns the screen here (src/xb_gl.c) */
#define SDL_GL_GetProcAddress  xb_gl_get_proc_address
#define SDL_GL_SetSwapInterval xb_gl_set_swap_interval
#define SDL_GL_GetDrawableSize xb_gl_get_drawable_size
#ifndef XB_NO_FORMAT_MACROS
/* see xb_format.h: nxdk's own versions do not know about floats */
#include "xb_format.h"
#undef  _vsnprintf
#undef  _snprintf
#define atof      xb_atof
#define strtod    xb_strtod
#define vsnprintf xb_vsnprintf
#define snprintf  xb_snprintf
#define vsprintf  xb_vsprintf
#define sprintf   xb_sprintf
#define vfprintf  xb_vfprintf
#define fprintf   xb_fprintf
#define vsscanf   xb_vsscanf
#define sscanf    xb_sscanf
#endif
#ifndef strcasecmp
#define strcasecmp  _stricmp
#define strncasecmp _strnicmp
#endif
#endif
#endif
