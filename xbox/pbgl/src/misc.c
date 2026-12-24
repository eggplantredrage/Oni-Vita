#include <pbkit/pbkit.h>

#include "GL/gl.h"
#include "GL/glext.h"
#include "types.h"
#include "error.h"
#include "push.h"
#include <string.h>
#include "state.h"
#include "immediate.h"

/* GL FUNCTIONS BEGIN */

GL_API void glClear(GLbitfield mask) {
  pbgl_push_reserve();
  pbgl_imm_close();
  GLuint nvmask = 0;
  if (mask & GL_COLOR_BUFFER_BIT)   nvmask |= NV097_CLEAR_SURFACE_COLOR;
  if (mask & GL_DEPTH_BUFFER_BIT)   nvmask |= NV097_CLEAR_SURFACE_Z;
  if (mask & GL_STENCIL_BUFFER_BIT) nvmask |= NV097_CLEAR_SURFACE_STENCIL;
  GLuint *p = pb_begin();
  p = push_command_parameter(p, NV097_SET_COLOR_CLEAR_VALUE, pbgl.clear_color);
  // for some reason it wants me to set the clear value every time immediately before the clear
  p = push_command_parameter(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, pbgl.clear_zstencil);
  p = push_command_parameter(p, NV097_CLEAR_SURFACE, nvmask);
  pb_end(p);
}

GL_API void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, GLvoid *pixels) {
  // not implemented: hand back zeroes rather than whatever was in the buffer
  const GLuint bpp = (type == GL_FLOAT) ? 4 : (format == GL_RGB) ? 3 : 4;
  memset(pixels, 0, width * height * bpp);
}

// TODO: figure out how the fuck to do this properly

GL_API void glFinish(void) {
  pbgl_imm_close();
  while (pb_busy());
}

GL_API void glFlush(void) {
  // ?
}
