#ifndef _PBGL_IMMEDIATE_H
#define _PBGL_IMMEDIATE_H

#include "GL/gl.h"

// ends the batched primitive that is still open on the GPU, if any
void pbgl_imm_close(void);
// makes sure there is room for at least PBGL_PUSH_SLACK more bytes of commands
void pbgl_push_reserve(void);
// rewinds the push buffer (waits for the GPU to catch up first)
void pbgl_push_rewind(void);

#define PBGL_PUSH_SIZE  (1024 * 1024) // must be a power of two
#define PBGL_PUSH_SLACK (96 * 1024)

#endif // _PBGL_IMMEDIATE_H
