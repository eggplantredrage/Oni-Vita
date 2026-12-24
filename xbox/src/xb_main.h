#ifndef XB_MAIN_H
#define XB_MAIN_H
#include <stdint.h>

#define XB_SAVE_DIR "E:\\UDATA\\4f4e4958"          /* saves, settings and logs */
#define XB_LOG_PATH XB_SAVE_DIR "\\xbox_log.txt"

int  xb_guarded_call(int (*fn)(void *), void *arg);
void xb_log_close(void);
void xb_log_memory(const char *when);
void xb_show_text_screen(void);     /* leaves GL mode so that text is visible */
void xb_gl_started(void);           /* called once pbGL owns the screen */
void xb_make_path(const char *path, int for_write, char *out, unsigned n);
#endif
