#include "psp_raw.h"
#include "psp_main.h"
#include <pspkernel.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

typedef struct Chunk { struct Chunk *next; uint32_t used, size; } Chunk;   /* data follows */
typedef struct Kept { struct Kept *next; uint32_t offset; void *copy; } Kept;

typedef struct {
	SceUID   file;
	uint32_t size;
	Chunk   *chunks;
	Kept    *shared;
} Map;

static Map maps[PSP_RAW_MAPS];
static SceUID io_lock = -1;
PspRawStats psp_raw_stats;
void (*psp_raw_on_unmap)(const void *base, uint32_t size);

static void lock(void)
{
	if (io_lock < 0) io_lock = sceKernelCreateSema("raw", 0, 1, 1, NULL); /* the first call is during startup */
	sceKernelWaitSema(io_lock, 1, NULL);
}
static void unlock(void) { sceKernelSignalSema(io_lock, 1); }

static int find(const void *address, uint32_t *offset)
{
	uint32_t a = (uint32_t)address - PSP_RAW_BASE;
	*offset = a % PSP_RAW_SPAN;
	return (int)(a / PSP_RAW_SPAN);
}

/* with the lock held */
static uint32_t read_at(int m, uint32_t offset, void *dst, uint32_t size)
{
	int n;
	if (!maps[m].size || offset >= maps[m].size) return 0;
	if (size > maps[m].size - offset) size = maps[m].size - offset;
	psp_raw_stats.reads++;
	if (sceIoLseek32(maps[m].file, offset, PSP_SEEK_SET) < 0) return 0;
	n = sceIoRead(maps[m].file, dst, size);
	return n < 0 ? 0 : (uint32_t)n;
}

/* ------------------------------------------ sounds, and all the small pieces
   Thousands of little tables are read while a level loads, from a few places in
   turn. */
#define CACHE_BLOCK  (16 * 1024)
#define CACHE_BLOCKS 64
static struct { int map; uint32_t block, used; uint8_t *data; } snd[CACHE_BLOCKS];
static uint32_t snd_clock;

uint32_t psp_raw_read_cached(const void *address, void *dst, uint32_t size)
{
	uint32_t offset, done = 0;
	int m = find(address, &offset);
	lock();
	if (offset < maps[m].size && size > maps[m].size - offset) size = maps[m].size - offset;
	if (offset >= maps[m].size) size = 0;
	while (done < size) {
		uint32_t b = (offset + done) / CACHE_BLOCK, in = (offset + done) % CACHE_BLOCK, n = CACHE_BLOCK - in;
		int i, old = 0;
		for (i = 0; i < CACHE_BLOCKS; i++) {
			if (snd[i].data && snd[i].map == m && snd[i].block == b) break;
			if (snd[i].used < snd[old].used) old = i;
		}
		if (i == CACHE_BLOCKS) {
			i = old;
			if (!snd[i].data && !(snd[i].data = memalign(64, CACHE_BLOCK))) break;
			snd[i].map = m;
			snd[i].block = b;
			read_at(m, b * CACHE_BLOCK, snd[i].data, CACHE_BLOCK);
			psp_raw_stats.sound_loads++;
		}
		snd[i].used = ++snd_clock;
		if (n > size - done) n = size - done;
		memcpy((uint8_t *)dst + done, snd[i].data + in, n);
		done += n;
	}
	unlock();
	return done;
}

/* --------------------------------------------------------------- animations */
#define ANIM_BUDGET (1536 * 1024)
#define ANIM_HASH   256
typedef struct Anim { struct Anim *hash_next, *prev, *next; const void *key; uint32_t size; } Anim; /* data follows */
static Anim *hash[ANIM_HASH], *newest, *oldest;
static uint32_t anim_bytes;
#define HASH(k) (((uint32_t)(k) >> 4 ^ (uint32_t)(k) >> 12) % ANIM_HASH)

static void unlink_anim(Anim *a)
{
	if (a->prev) a->prev->next = a->next; else newest = a->next;
	if (a->next) a->next->prev = a->prev; else oldest = a->prev;
}
static void front_anim(Anim *a)
{
	a->prev = NULL;
	a->next = newest;
	if (newest) newest->prev = a; else oldest = a;
	newest = a;
}
static void drop_anim(Anim *a)
{
	Anim **p = &hash[HASH(a->key)];
	while (*p != a) p = &(*p)->hash_next;
	*p = a->hash_next;
	unlink_anim(a);
	anim_bytes -= a->size;
	free(a);
}

/* The data starts with the offsets of the parts. Each part is a quaternion,
   followed by (frame gap, quaternion) until the gaps add up to all frames. */
static uint32_t anim_size(const uint8_t *d, uint32_t have, unsigned parts, unsigned frames, unsigned quat)
{
	uint32_t p, at = 0;
	if (have < parts * 2) return 0;
	p = ((const uint16_t *)d)[parts - 1] + quat;
	do {
		if (p + 1 + quat > have) return 0;
		at += d[p];
		if (d[p] == 0 && at == 0 && frames > 1) return p + 1 + quat; /* damaged */
		p += 1 + quat;
	} while (at + 1 < frames);
	return p;
}

const void *psp_raw_animation(const void *address, unsigned parts, unsigned frames, unsigned quat)
{
	static uint8_t *buffer;
	uint32_t offset, want, got, size = 0;
	Anim *a;
	int m;

	if (!psp_raw_is(address)) return address;
	for (a = hash[HASH(address)]; a; a = a->hash_next)
		if (a->key == address) {
			if (a != newest) { unlink_anim(a); front_anim(a); }
			return a + 1;
		}

	if (!buffer) buffer = memalign(64, 80 * 1024);
	if (!buffer) return NULL;
	m = find(address, &offset);
	for (want = 8 * 1024; !size && want <= 80 * 1024; want = want < 65536 ? want * 4 : want * 2) {
		if (want > 80 * 1024) want = 80 * 1024;
		lock();
		got = read_at(m, offset, buffer, want);
		unlock();
		size = anim_size(buffer, got, parts, frames, quat);
		if (got < want || want == 80 * 1024) break;
	}
	psp_raw_stats.animation_loads++;
	if (!size) { xb_log("[raw] strange animation at %08x", (unsigned)address); size = got; }
	while (oldest && anim_bytes + size > ANIM_BUDGET) drop_anim(oldest);
	a = malloc(sizeof(*a) + size);
	if (!a) return buffer;
	a->key = address;
	a->size = size;
	memcpy(a + 1, buffer, size);
	a->hash_next = hash[HASH(address)];
	hash[HASH(address)] = a;
	front_anim(a);
	anim_bytes += size;
	psp_raw_stats.animations = anim_bytes;
	return a + 1;
}

/* ---------------------------------------------------------------- the rest */
uint32_t psp_raw_read(const void *address, void *dst, uint32_t size)
{
	uint32_t offset, n;
	int m = find(address, &offset);
	lock();
	n = read_at(m, offset, dst, size);
	unlock();
	return n;
}

void *psp_raw_keep(const void *address, uint32_t size, int shared)
{
	uint32_t offset, n;
	Chunk *c;
	Kept *k;
	void *p;
	int m;

	if (!psp_raw_is(address)) return (void *)address;
	m = find(address, &offset);
	if (offset == 0 || size == 0) return NULL;
	if (shared)
		for (k = maps[m].shared; k; k = k->next) if (k->offset == offset) return k->copy;

	size = (size + 15) & ~15u;
	c = maps[m].chunks;
	if (!c || c->size - c->used < size) {
		uint32_t room = size > 32 * 1024 ? size : 64 * 1024;
		c = memalign(16, sizeof(Chunk) + 16 + room);
		if (!c) { xb_log("[raw] out of memory"); return NULL; }
		c->size = room;
		c->used = 0;
		/* a chunk of its own must not hide the one that still has room */
		if (room == size && maps[m].chunks) { c->next = maps[m].chunks->next; maps[m].chunks->next = c; }
		else { c->next = maps[m].chunks; maps[m].chunks = c; }
		psp_raw_stats.kept += room;
	}
	p = (uint8_t *)(((uint32_t)(c + 1) + 15) & ~15u) + c->used;
	c->used += size;
	n = psp_raw_read_cached(address, p, size);
	if (n < size) memset((uint8_t *)p + n, 0, size - n);
	if (shared && (k = malloc(sizeof(*k))) != NULL) {
		k->offset = offset;
		k->copy = p;
		k->next = maps[m].shared;
		maps[m].shared = k;
	}
	return p;
}

void *psp_raw_map(const char *path, uint32_t *size)
{
	SceOff end;
	SceUID f;
	int m;
	for (m = 0; m < PSP_RAW_MAPS && maps[m].size; m++) {}
	if (m == PSP_RAW_MAPS) return NULL;
	f = sceIoOpen(path, PSP_O_RDONLY, 0777);
	if (f < 0) return NULL;
	end = sceIoLseek(f, 0, PSP_SEEK_END);
	if (end <= 0 || end > PSP_RAW_SPAN) { sceIoClose(f); return NULL; }
	maps[m].file = f;
	maps[m].size = *size = (uint32_t)end;
	maps[m].chunks = NULL;
	maps[m].shared = NULL;
	return (void *)(PSP_RAW_BASE + m * PSP_RAW_SPAN);
}

void psp_raw_unmap(void *base)
{
	uint32_t offset;
	Anim *a, *next;
	Chunk *c;
	Kept *k;
	int i, m = find(base, &offset);
	if (!psp_raw_is(base) || !maps[m].size) return;
	if (psp_raw_on_unmap) psp_raw_on_unmap(base, maps[m].size);
	for (a = newest; a; a = next) {
		next = a->next;
		if (find(a->key, &offset) == m) drop_anim(a);
	}
	lock();
	for (i = 0; i < CACHE_BLOCKS; i++) if (snd[i].data && snd[i].map == m) { snd[i].map = -1; snd[i].used = 0; }
	sceIoClose(maps[m].file);
	maps[m].size = 0;
	while ((c = maps[m].chunks) != NULL) { maps[m].chunks = c->next; psp_raw_stats.kept -= c->size; free(c); }
	while ((k = maps[m].shared) != NULL) { maps[m].shared = k->next; free(k); }
	unlock();
}
