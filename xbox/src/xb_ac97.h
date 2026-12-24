#ifndef XB_AC97_H
#define XB_AC97_H
#include <stdint.h>
/* Plays 48 kHz 16-bit stereo. `fill` is called from a thread of its own and
   writes `frames` frames. Returns 0 if it worked. */
int xb_ac97_start(void (*fill)(int16_t *out, int frames));
void xb_ac97_stop(void);
/* fill() is not running between these two */
void xb_ac97_lock(void);
void xb_ac97_unlock(void);
#endif
