/* Swizzles one mip level by stepping through the interleaved address bits.
 * Plain C with no Xbox dependencies so that it can be tested on a PC. */
#ifndef _PBGL_SWIZZLE_FAST_H
#define _PBGL_SWIZZLE_FAST_H

#include <stdint.h>

static inline void swizzle_level(void *dst, const void *src, unsigned w, unsigned h, unsigned bytespp) {
  uint32_t mx = 0, my = 0, out = 1;
  for (uint32_t bit = 1; bit < w || bit < h; bit <<= 1) {
    if (bit < w) { mx |= out; out <<= 1; }
    if (bit < h) { my |= out; out <<= 1; }
  }

#define SWZ_LOOP(T) do { \
    const T *s = (const T *)src; T *d = (T *)dst; \
    for (uint32_t y = 0, v = 0; y < h; ++y, v = (v - my) & my) \
      for (uint32_t x = 0, u = 0; x < w; ++x, u = (u - mx) & mx) \
        d[u | v] = *s++; \
  } while (0)

  switch (bytespp) {
    case 1: SWZ_LOOP(uint8_t); break;
    case 2: SWZ_LOOP(uint16_t); break;
    case 4: SWZ_LOOP(uint32_t); break;
  }
#undef SWZ_LOOP
}

#endif // _PBGL_SWIZZLE_FAST_H
