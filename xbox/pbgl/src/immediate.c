#include <stdlib.h>
#include <limits.h>
#include <pbkit/pbkit.h>

#include "GL/gl.h"
#include "GL/glext.h"
#include "types.h"
#include "error.h"
#include "texture.h"
#include "array.h"
#include "misc.h"
#include "push.h"
#include "state.h"
#include "immediate.h"

static GLuint *push_base = NULL;

void pbgl_push_rewind(void) {
  while (pb_busy());
  pb_reset();
  push_base = pb_begin();
}

static inline GLuint *push_attr_vec4f(GLuint *p, GLuint array, vec4f v) {
    p = push_command(p, NV097_SET_VERTEX_DATA4F_M + array * 4 * 4, 4);
    p = push_float(p, v.x);
    p = push_float(p, v.y);
    p = push_float(p, v.z);
    p = push_float(p, v.w);
    return p;
}

static inline GLuint *push_attr_vec3f(GLuint *p, GLuint array, vec3f v) {
    p = push_command(p, NV097_SET_VERTEX_DATA4F_M + array * 4 * 4, 4);
    p = push_float(p, v.x);
    p = push_float(p, v.y);
    p = push_float(p, v.z);
    p = push_float(p, 0.f);
    return p;
}

/* GL FUNCTIONS BEGIN */

/* Oni/Xbox: consecutive GL_TRIANGLES or GL_QUADS primitives drawn with no state
 * change in between share a single NV097 BEGIN/END pair. `open_prim` is the
 * primitive that is still open on the GPU side (0 = none). Everything that
 * pushes other commands has to call pbgl_imm_close() first. */
static GLuint open_prim = 0;
static GLuint vtx_since_begin = 0;

void pbgl_imm_close(void) {
  if (open_prim) {
    GLuint *p = pb_begin();
    p = push_command_parameter(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
    open_prim = 0;
  }
}

static inline GLuint *imm_open(GLuint *p) {
  p = push_command_parameter(p, NV097_SET_BEGIN_END, pbgl.imm.prim);
  open_prim = pbgl.imm.prim;
  return p;
}

void pbgl_push_reserve(void) {
  const GLuint used = (GLuint)((GLubyte *)pb_begin() - (GLubyte *)push_base);
  if (used + PBGL_PUSH_SLACK > PBGL_PUSH_SIZE) {
    pbgl_imm_close();
    pbgl_push_rewind();
  }
}

GL_API void glBegin(GLenum prim) {
  if (pbgl.imm.active) {
    // already in begin .. end
    pbgl_set_error(GL_INVALID_OPERATION);
    return;
  }

  // NV2A prim type values are the same as GL prim types,
  // but with 1 added to account for OP_END = 0, and they go from 1 to A
  if (prim >= 0xA) {
    pbgl_set_error(GL_INVALID_ENUM);
    return;
  }

  pbgl.imm.prim = prim + 1;
  pbgl.imm.num = 0;
  pbgl.imm.flags = 0;
  vtx_since_begin = 0;

  const GLboolean mergeable = (prim == GL_TRIANGLES || prim == GL_QUADS);

  pbgl_push_reserve();

  if (pbgl.state_dirty || open_prim != pbgl.imm.prim || !mergeable) {
    pbgl_imm_close();
    pbgl_state_flush();
  }

  pbgl.imm.active = GL_TRUE;
  pbgl.imm.ptr = pb_begin();
  if (!open_prim) pbgl.imm.ptr = imm_open(pbgl.imm.ptr);
}

GL_API void glEnd(void) {
  if (!pbgl.imm.active) {
    // not in begin .. end
    pbgl_set_error(GL_INVALID_OPERATION);
    return;
  }

  pb_end(pbgl.imm.ptr);
  pbgl.imm.active = GL_FALSE;
  pbgl.imm.ptr = NULL;

  if (pbgl.imm.prim != GL_TRIANGLES + 1 && pbgl.imm.prim != GL_QUADS + 1)
    pbgl_imm_close();
}

static GLuint imm_color = 0xFFFFFFFF; // R in the low byte, A in the high byte

static inline GLuint clamp_ub(GLfloat f) {
  return (f <= 0.f) ? 0 : (f >= 1.f) ? 255 : (GLuint)(f * 255.f + 0.5f);
}

GL_API void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
  pbgl.imm.color_flag = GL_TRUE;
  pbgl.varray[VARR_COLOR1].value.r = r;
  pbgl.varray[VARR_COLOR1].value.g = g;
  pbgl.varray[VARR_COLOR1].value.b = b;
  pbgl.varray[VARR_COLOR1].value.a = a;
  pbgl.varray[VARR_COLOR1].dirty = GL_TRUE;
  imm_color = clamp_ub(r) | (clamp_ub(g) << 8) | (clamp_ub(b) << 16) | (clamp_ub(a) << 24);
}

GL_API void glColor4fv(const GLfloat *v) {
  glColor4f(v[0], v[1], v[2], v[3]);
}

GL_API void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) {
  const GLfloat k = 1.f / 255.f;
  pbgl.imm.color_flag = GL_TRUE;
  pbgl.varray[VARR_COLOR1].value.r = (GLfloat)r * k;
  pbgl.varray[VARR_COLOR1].value.g = (GLfloat)g * k;
  pbgl.varray[VARR_COLOR1].value.b = (GLfloat)b * k;
  pbgl.varray[VARR_COLOR1].value.a = (GLfloat)a * k;
  pbgl.varray[VARR_COLOR1].dirty = GL_TRUE;
  imm_color = r | ((GLuint)g << 8) | ((GLuint)b << 16) | ((GLuint)a << 24);
}

GL_API void glColor4ubv(const GLubyte *v) {
  glColor4ub(v[0], v[1], v[2], v[3]);
}

GL_API void glColor3f(GLfloat r, GLfloat g, GLfloat b) {
  glColor4f(r, g, b, 1.f);
}

GL_API void glColor3fv(const GLfloat *v) {
  glColor4f(v[0], v[1], v[2], 1.f);
}

GL_API void glColor3ub(GLubyte r, GLubyte g, GLubyte b) {
  glColor4ub(r, g, b, 255);
}

GL_API void glColor3ubv(const GLubyte *v) {
  glColor4ub(v[0], v[1], v[2], 255);
}

GL_API void glSecondaryColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
  pbgl.imm.color2_flag = GL_TRUE;
  pbgl.varray[VARR_COLOR2].value.r = r;
  pbgl.varray[VARR_COLOR2].value.g = g;
  pbgl.varray[VARR_COLOR2].value.b = b;
  pbgl.varray[VARR_COLOR2].value.a = a;
  pbgl.varray[VARR_COLOR2].dirty = GL_TRUE;
}

GL_API void glSecondaryColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) {
  glSecondaryColor4f((GLfloat)r / 255.f, (GLfloat)g / 255.f, (GLfloat)b / 255.f, (GLfloat)a / 255.f);
}

GL_API void glSecondaryColor3f(GLfloat r, GLfloat g, GLfloat b) {
  glSecondaryColor4f(r, g, b, 1.f);
}

GL_API void glSecondaryColor3ub(GLubyte r, GLubyte g, GLubyte b) {
  glSecondaryColor4ub(r, g, b, 255);
}

GL_API void glTexCoord4f(GLfloat s, GLfloat t, GLfloat r, GLfloat q) {
  pbgl.imm.texcoord_flag = GL_TRUE;
  pbgl.varray[VARR_TEXCOORD].value.x = s;
  pbgl.varray[VARR_TEXCOORD].value.y = t;
  pbgl.varray[VARR_TEXCOORD].value.z = r;
  pbgl.varray[VARR_TEXCOORD].value.w = q;
  pbgl.varray[VARR_TEXCOORD].dirty = GL_TRUE;
}

GL_API void glTexCoord3f(GLfloat s, GLfloat t, GLfloat r) {
  glTexCoord4f(s, t, r, 1.f);
}

GL_API void glTexCoord3fv(const GLfloat *v) {
  glTexCoord4f(v[0], v[1], v[2], 1.f);
}

GL_API void glTexCoord3i(GLint s, GLint t, GLint r) {
  glTexCoord4f((GLfloat)s, (GLfloat)t, (GLfloat)r, 1.f);
}

GL_API void glTexCoord3iv(const GLint *v) {
  glTexCoord4f((GLfloat)v[0], (GLfloat)v[1], (GLfloat)v[2], 1.f);
}

GL_API void glTexCoord2f(GLfloat s, GLfloat t) {
  glTexCoord4f(s, t, 0.f, 1.f);
}

GL_API void glTexCoord2fv(const GLfloat *v) {
  glTexCoord4f(v[0], v[1], 0.f, 1.f);
}

GL_API void glTexCoord2i(GLint s, GLint t) {
  glTexCoord4f((GLfloat)s, (GLfloat)t, 0.f, 1.f);
}

GL_API void glTexCoord2iv(const GLint *v) {
  glTexCoord4f((GLfloat)v[0], (GLfloat)v[1], 0.f, 1.f);
}

GL_API void glMultiTexCoord4f(GLenum unit, GLfloat s, GLfloat t, GLfloat r, GLfloat q) {
  unit -= GL_TEXTURE0;
  pbgl.imm.multitexcoord_flag = GL_TRUE;
  pbgl.tex[unit].varray.value.x = s;
  pbgl.tex[unit].varray.value.y = t;
  pbgl.tex[unit].varray.value.z = r;
  pbgl.tex[unit].varray.value.w = q;
  pbgl.tex[unit].varray.dirty = GL_TRUE;
}

GL_API void glMultiTexCoord3f(GLenum unit, GLfloat s, GLfloat t, GLfloat r) {
  glMultiTexCoord4f(unit, s, t, r, 1.f);
}

GL_API void glMultiTexCoord2f(GLenum unit, GLfloat s, GLfloat t) {
  glMultiTexCoord4f(unit, s, t, 0.f, 1.f);
}

GL_API void glNormal3f(GLfloat x, GLfloat y, GLfloat z) {
  pbgl.imm.normal_flag = GL_TRUE;
  pbgl.varray[VARR_NORMAL].value.x = x;
  pbgl.varray[VARR_NORMAL].value.y = y;
  pbgl.varray[VARR_NORMAL].value.z = z;
  pbgl.varray[VARR_NORMAL].dirty = GL_TRUE;
}

GL_API void glNormal3fv(const GLfloat *v) {
  glNormal3f(v[0], v[1], v[2]);
}

GL_API void glNormal3d(GLdouble x, GLdouble y, GLdouble z) {
  glNormal3f((GLfloat)x, (GLfloat)y, (GLfloat)z);
}

GL_API void glNormal3dv(const GLdouble *v) {
  glNormal3f((GLfloat)v[0], (GLfloat)v[1], (GLfloat)v[2]);
}

GL_API void glFogCoordf(GLfloat x) {
  pbgl.varray[VARR_FOG].value.x = x;
  pbgl.imm.fogcoord_flag = GL_TRUE;
}

GL_API void glFogCoordd(GLdouble x) {
  pbgl.varray[VARR_FOG].value.x = (GLfloat)x;
  pbgl.imm.fogcoord_flag = GL_TRUE;
}

GL_API void glVertex4f(GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
  if (!pbgl.imm.active) {
    pbgl_set_error(GL_INVALID_OPERATION);
    return;
  }

  // a very long primitive list: split it at a primitive boundary so that the
  // push buffer never overflows
  if (vtx_since_begin >= 384 &&
      ((pbgl.imm.prim == GL_TRIANGLES + 1 && vtx_since_begin % 3 == 0) ||
       (pbgl.imm.prim == GL_QUADS + 1 && vtx_since_begin % 4 == 0))) {
    pb_end(pbgl.imm.ptr);
    pbgl_push_reserve();
    pbgl.imm.ptr = pb_begin();
    if (!open_prim) pbgl.imm.ptr = imm_open(pbgl.imm.ptr);
    vtx_since_begin = 0;
  }

  GLuint *p = pbgl.imm.ptr;

  p = push_command_parameter(p, NV097_SET_VERTEX_DATA4UB + NV2A_VERTEX_ATTR_DIFFUSE * 4, imm_color);

  if (pbgl.imm.color2_flag)
    p = push_attr_vec4f(p, NV2A_VERTEX_ATTR_SPECULAR, pbgl.varray[VARR_COLOR2].value);

  if (pbgl.imm.normal_flag)
    p = push_attr_vec3f(p, NV2A_VERTEX_ATTR_NORMAL, pbgl.varray[VARR_NORMAL].value.vec3);

  if (pbgl.imm.multitexcoord_flag) {
    // load different texcoords for each texture unit that is enabled
    for (int i = 0; i < TEXUNIT_COUNT; ++i)
      if (pbgl.tex[i].enabled)
        p = push_attr_vec4f(p, NV2A_VERTEX_ATTR_TEXTURE0 + i, pbgl.tex[i].varray.value);
  } else if (pbgl.imm.texcoord_flag) {
    // load the same texcoords for all enabled units
    for (int i = 0; i < TEXUNIT_COUNT; ++i)
      if (pbgl.tex[i].enabled)
        p = push_attr_vec4f(p, NV2A_VERTEX_ATTR_TEXTURE0 + i, pbgl.varray[VARR_TEXCOORD].value);
  }

  if (w == 1.f) {
    p = push_command(p, NV097_SET_VERTEX3F, 3);
    p = push_float(p, x);
    p = push_float(p, y);
    p = push_float(p, z);
  } else {
    p = push_command(p, NV097_SET_VERTEX4F, 4);
    p = push_float(p, x);
    p = push_float(p, y);
    p = push_float(p, z);
    p = push_float(p, w);
  }

  pbgl.imm.ptr = p;
  ++pbgl.imm.num;
  ++vtx_since_begin;
}

GL_API void glVertex4fv(const GLfloat *v) {
  glVertex4f(v[0], v[1], v[2], v[3]);
}

GL_API void glVertex4i(GLint x, GLint y, GLint z, GLint w) {
  glVertex4f((GLfloat)x, (GLfloat)y, (GLfloat)z, (GLfloat)w);
}

GL_API void glVertex4iv(const GLint *v) {
  glVertex4f((GLfloat)v[0], (GLfloat)v[1], (GLfloat)v[2], (GLfloat)v[3]);
}

GL_API void glVertex3f(GLfloat x, GLfloat y, GLfloat z) {
  glVertex4f(x, y, z, 1.f);
}

GL_API void glVertex3fv(const GLfloat *v) {
  glVertex4f(v[0], v[1], v[2], 1.f);
}

GL_API void glVertex3i(GLint x, GLint y, GLint z) {
  glVertex4f((GLfloat)x, (GLfloat)y, (GLfloat)z, 1.f);
}

GL_API void glVertex3iv(const GLint *v) {
  glVertex4f((GLfloat)v[0], (GLfloat)v[1], (GLfloat)v[2], 1.f);
}

GL_API void glVertex2f(GLfloat x, GLfloat y) {
  glVertex4f(x, y, 0.f, 1.f);
}

GL_API void glVertex2fv(const GLfloat *v) {
  glVertex4f(v[0], v[1], 0.f, 1.f);
}

GL_API void glVertex2i(GLint x, GLint y) {
  glVertex4f((GLfloat)x, (GLfloat)y, 0.f, 1.f);
}

GL_API void glVertex2iv(const GLint *v) {
  glVertex4f((GLfloat)v[0], (GLfloat)v[1], 0.f, 1.f);
}

GL_API void glRectf(GLfloat x1, GLfloat y1, GLfloat x2, GLfloat y2) {
  // by spec glRect is "exactly equivalent" to this
  glBegin(GL_POLYGON);
    glVertex2f(x1, y1);
    glVertex2f(x2, y1);
    glVertex2f(x2, y2);
    glVertex2f(x1, y2);
  glEnd();
}

GL_API void glRecti(GLint x1, GLint y1, GLint x2, GLint y2) {
  glRectf((GLfloat)x1, (GLfloat)y1, (GLfloat)x2, (GLfloat)y2);
}

GL_API void glRectfv(const GLfloat *v1, const GLfloat *v2) {
  glRectf(v1[0], v1[1], v2[0], v2[1]);
}

GL_API void glRectiv(const GLint *v1, const GLint *v2) {
  glRectf((GLfloat)v1[0], (GLfloat)v1[1], (GLfloat)v2[0], (GLfloat)v2[1]);
}
