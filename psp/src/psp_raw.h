/* level*.raw without virtual memory.
 *
 * The engine wants these files (up to 37 MB each) mapped into memory. On the PSP
 * a "mapping" is only a range of addresses that nothing is ever at. The engine
 * can keep and add to such addresses, and the few places that use the data ask
 * for it here:
 *   textures    read when they are uploaded          psp_raw_read
 *   sounds      read block by block by the mixer     psp_raw_read_cached
 *   animations  key frames, kept in a cache          psp_raw_animation
 *   the rest    small tables, kept with the level    psp_raw_keep
 */
#ifndef PSP_RAW_H
#define PSP_RAW_H
#include <stdint.h>

#define PSP_RAW_BASE 0xA0000000u
#define PSP_RAW_SPAN 0x04000000u     /* 64 MB for each file */
#define PSP_RAW_MAPS 8

static inline int psp_raw_is(const void *p)
{
	return (uint32_t)p - PSP_RAW_BASE < PSP_RAW_SPAN * PSP_RAW_MAPS;
}

void *psp_raw_map(const char *path, uint32_t *size);
void  psp_raw_unmap(void *base);

/* Copies from an address in a mapping. Returns the number of bytes that exist.
   Can be called from any thread. */
uint32_t psp_raw_read(const void *address, void *dst, uint32_t size);
/* The same, for sounds and small pieces: through a cache of 1 MB. */
uint32_t psp_raw_read_cached(const void *address, void *dst, uint32_t size);

/* A copy that lives as long as the mapping. The same address gives the same copy
   if it was asked for with shared set. NULL and ordinary pointers come back as
   they are. */
void *psp_raw_keep(const void *address, uint32_t size, int shared);

/* All key frames of an animation (main thread only). The result is valid until
   the next call. */
const void *psp_raw_animation(const void *address, unsigned parts, unsigned frames, unsigned quat_size);

extern void (*psp_raw_on_unmap)(const void *base, uint32_t size);

typedef struct { uint32_t kept, animations, animation_loads, sound_loads, reads; } PspRawStats;
extern PspRawStats psp_raw_stats;
#endif
