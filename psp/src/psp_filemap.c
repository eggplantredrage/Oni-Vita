/* BFrFile_Map for the PSP. level*.raw stays on the Memory Stick (psp_raw.h);
   everything else is read into memory. */
#include "BFW.h"
#include "BFW_FileManager.h"
#include "psp_raw.h"
#include "psp_main.h"
#include <pspiofilemgr.h>
#include <malloc.h>

struct BFtFileMapping { void *base; UUtBool raw; };

/* One level is loaded at a time. The space for it is kept, as big as the largest
   level of the game: after a while there might not be so much in one piece. */
#define LEVEL_BYTES (12830 * 1024)
#define LEVEL_MIN   (4 * 1024 * 1024)
static void *level_space;
static UUtBool level_space_used;

static void *get_space(UUtUns32 size)
{
	if (size >= LEVEL_MIN && size <= LEVEL_BYTES && !level_space_used) {
		if (!level_space) level_space = memalign(64, LEVEL_BYTES);
		if (level_space) { level_space_used = UUcTrue; return level_space; }
	}
	return memalign(64, size);
}
static void free_space(void *p)
{
	if (p && p == level_space) level_space_used = UUcFalse;
	else free(p);
}

UUtError BFrFile_Map(BFtFileRef *inFileRef, UUtUns32 inOffset, BFtFileMapping **outMapping, void **outPtr, UUtUns32 *outSize)
{
	size_t len = strlen(inFileRef->name);
	BFtFileMapping *m;

	*outMapping = NULL; *outPtr = NULL; *outSize = 0;
	if (inOffset != 0) return UUcError_Generic; /* nothing in the game does this */
	m = UUrMemory_Block_New(sizeof(*m));
	if (!m) return UUcError_OutOfMemory;
	m->base = NULL;
	m->raw = len > 4 && strcasecmp(inFileRef->name + len - 4, ".raw") == 0;
	if (m->raw) {
		m->base = psp_raw_map(inFileRef->name, outSize);
	} else {
		SceUID f = sceIoOpen(inFileRef->name, PSP_O_RDONLY, 0777);
		if (f >= 0) {
			UUtUns32 off, size = (UUtUns32)sceIoLseek32(f, 0, PSP_SEEK_END);
			sceIoLseek32(f, 0, PSP_SEEK_SET);
			m->base = get_space(size);
			for (off = 0; m->base && off < size; ) {
				int n = sceIoRead(f, (char *)m->base + off, UUmMin(size - off, 512 * 1024));
				if (n <= 0) { free_space(m->base); m->base = NULL; break; }
				off += n;
			}
			sceIoClose(f);
			*outSize = size;
		}
	}
	if (!m->base) {
		xb_log("[map] could not map %s (%u bytes)", inFileRef->name, (unsigned)*outSize);
		xb_log_memory("map failure");
		UUrMemory_Block_Delete(m);
		return *outSize ? UUcError_OutOfMemory : BFcError_FileNotFound;
	}
	xb_log("[map] %s: %u KB", inFileRef->name, (unsigned)(*outSize / 1024));
	if (!m->raw) xb_log_memory("after map");
	*outPtr = m->base;
	*outMapping = m;
	return UUcError_None;
}

void BFrFile_UnMap(BFtFileMapping *inMapping)
{
	if (inMapping->raw) psp_raw_unmap(inMapping->base);
	else free_space(inMapping->base);
	UUrMemory_Block_Delete(inMapping);
}
