#ifndef VITA_MAIN_H
#define VITA_MAIN_H
#include <stdint.h>
void xb_log(const char *fmt, ...);
void xb_log_memory(const char *when);
void vita_log_close(void);
char *vita_getenv(const char *name);
void vita_frame_done(void);
extern void (*vita_on_unmap)(const void *base, uint32_t size);
extern uint32_t vita_mapped_bytes;
const void *vita_find_mapped(const char *name, uint32_t *size);

/* plain text on the screen, for when the game cannot start */
void vita_text_screen(const char *text);
#endif
