#ifndef PSP_MAIN_H
#define PSP_MAIN_H
#include <stdint.h>
void xb_log(const char *fmt, ...);
void psp_log_close(void);
void xb_log_memory(const char *when);
int  psp_quitting(void);
#endif
