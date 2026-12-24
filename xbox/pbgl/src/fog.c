#include <pbkit/pbkit.h>

#include "GL/gl.h"
#include "GL/glext.h"
#include "types.h"
#include "error.h"
#include "push.h"
#include "state.h"
#include "fog.h"

/* Linear fog on eye-space depth, which is all that Oni uses. */

static GLfloat fog_start = 0.f;
static GLfloat fog_end = 1.f;

static inline void fog_changed(void) {
  pbgl.state_dirty = pbgl.fog.dirty = GL_TRUE;
}

GLuint *pbgl_fog_push(GLuint *p) {
  const GLfloat range = fog_end - fog_start;
  GLfloat bias, scale;

  if (range > 1e-6f || range < -1e-6f) {
    // the hardware evaluates (bias + scale * distance - 1) and clamps it;
    // the result is 1 at fog_start (no fog) and 0 at fog_end (all fog)
    scale = -1.f / range;
    bias = 2.f + fog_start / range;
  } else {
    scale = 0.f;
    bias = 2.f;
  }

  p = push_command_parameter(p, NV097_SET_FOG_MODE, NV097_SET_FOG_MODE_V_LINEAR);
  p = push_command_parameter(p, NV097_SET_FOG_GEN_MODE, NV097_SET_FOG_GEN_MODE_V_PLANAR);
  p = push_command(p, NV097_SET_FOG_PLANE, 4); // distance = -eye.z
  p = push_float(p, 0.f);
  p = push_float(p, 0.f);
  p = push_float(p, -1.f);
  p = push_float(p, 0.f);
  p = push_command(p, NV097_SET_FOG_PARAMS, 3);
  p = push_float(p, bias);
  p = push_float(p, scale);
  p = push_float(p, 0.f);
  p = push_command_parameter(p, NV097_SET_FOG_COLOR, pbgl.fog.color);
  p = push_command_boolean(p, NV097_SET_FOG_ENABLE, pbgl.flags.fog);
  return p;
}

/* GL FUNCTIONS BEGIN */

GL_API void glFogf(GLenum pname, GLfloat param) {
  switch (pname) {
    case GL_FOG_START: fog_start = param; break;
    case GL_FOG_END:   fog_end = param; break;
    case GL_FOG_MODE:  if ((GLenum)param != GL_LINEAR) pbgl_set_error(GL_INVALID_ENUM); break;
    default:           pbgl_set_error(GL_INVALID_ENUM); return;
  }
  fog_changed();
}

GL_API void glFogfv(GLenum pname, const GLfloat *params) {
  if (pname == GL_FOG_COLOR) {
    GLuint c = 0;
    for (int i = 0; i < 4; ++i) {
      const GLfloat f = params[i];
      c |= ((f <= 0.f) ? 0 : (f >= 1.f) ? 255 : (GLuint)(f * 255.f + 0.5f)) << (i * 8);
    }
    pbgl.fog.color = c;
    fog_changed();
  } else {
    glFogf(pname, params[0]);
  }
}

GL_API void glFogi(GLenum pname, GLint param) {
  glFogf(pname, (GLfloat)param);
}

GL_API void glFogiv(GLenum pname, const GLint *params) {
  glFogf(pname, (GLfloat)params[0]);
}
