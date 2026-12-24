/* What the engine's GL code needs on top of pbGL's headers. */
#ifndef XBOX_GL_H
#define XBOX_GL_H
#include <GL/gl.h>
#include <GL/glext.h>
#include <pbgl.h>

#ifndef GL_ARB_multitexture
#define GL_ARB_multitexture 1
#endif
#ifndef GL_MAX_TEXTURE_UNITS_ARB
#define GL_MAX_TEXTURE_UNITS_ARB 0x84E2
#endif
#ifndef GL_TEXTURE0_ARB
#define GL_TEXTURE0_ARB 0x84C0
#define GL_TEXTURE1_ARB 0x84C1
#endif
#include "xbox_gl_enums.h"

#ifndef GL_TEXTURE_IMAGE_SIZE_ARB
#define GL_TEXTURE_IMAGE_SIZE_ARB 0x86A0
#endif

/* only used to report on compression */
static inline void glGetTexLevelParameteriv(GLenum t, GLint l, GLenum p, GLint *v) { (void)t; (void)l; (void)p; *v = 0; }

/* There is one draw buffer, and pixel transfer is not used on this platform. */
static inline void glDrawBuffer(GLenum b) { (void)b; }
static inline void glReadBuffer(GLenum b) { (void)b; }
static inline void glPixelTransferf(GLenum p, GLfloat v) { (void)p; (void)v; }
#endif
