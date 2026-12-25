/* BFrFile_Map for the Vita: the whole file is read into memory of its own. */
#include "BFW.h"
#include "BFW_FileManager.h"
#include "vita_main.h"
#include <psp2/kernel/sysmem.h>
#include <fcntl.h>
#include <unistd.h>

struct BFtFileMapping { SceUID block; void *base; UUtUns32 size; struct BFtFileMapping *next; char name[256]; };
static BFtFileMapping *mappings;

/* The engine also opens the .raw files and reads thousands of small pieces out of
   them. That takes minutes from a memory card, and they are in memory already. */
const void *vita_find_mapped(const char *name, uint32_t *size)
{
	BFtFileMapping *m;
	for (m = mappings; m; m = m->next)
		if (strcmp(m->name, name) == 0) { *size = m->size; return m->base; }
	return NULL;
}

void (*vita_on_unmap)(const void *base, uint32_t size);
uint32_t vita_mapped_bytes;

UUtError BFrFile_Map(BFtFileRef *inFileRef, UUtUns32 inOffset, BFtFileMapping **outMapping, void **outPtr, UUtUns32 *outSize)
{
	BFtFileMapping *m;
	UUtUns32 off = 0, size;
	off_t end;
	int f;

	*outMapping = NULL; *outPtr = NULL; *outSize = 0;
	if (inOffset != 0) return UUcError_Generic; /* nothing in the game does this */
	f = open(inFileRef->name, O_RDONLY);
	if (f < 0) { xb_log("[map] cannot open %s", inFileRef->name); return BFcError_FileNotFound; }
	end = lseek(f, 0, SEEK_END);
	lseek(f, 0, SEEK_SET);
	size = end > 0 ? (UUtUns32)end : 0;
	m = UUrMemory_Block_New(sizeof(*m));
	if (!m) { close(f); return UUcError_OutOfMemory; }
	m->size = size;
	m->base = NULL;
	m->block = sceKernelAllocMemBlock("map", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (size + 4096) & ~4095u, NULL);
	if (m->block >= 0) sceKernelGetMemBlockBase(m->block, &m->base);
	while (m->base && off < size) {
		int n = read(f, (char *)m->base + off, UUmMin(size - off, 1024 * 1024));
		if (n <= 0) break;
		off += n;
	}
	close(f);
	if (!m->base || off < size) {
		xb_log("[map] %s: read %u of %u bytes (%08x)", inFileRef->name, (unsigned)off, (unsigned)size, (unsigned)m->block);
		if (m->block >= 0) sceKernelFreeMemBlock(m->block);
		UUrMemory_Block_Delete(m);
		xb_log_memory("map failure");
		return UUcError_OutOfMemory;
	}
	vita_mapped_bytes += size;
	xb_log("[map] %s: %u KB", inFileRef->name, (unsigned)(size / 1024));
	snprintf(m->name, sizeof(m->name), "%s", inFileRef->name);
	m->next = mappings;
	mappings = m;
	*outPtr = m->base;
	*outSize = size;
	*outMapping = m;
	return UUcError_None;
}

void BFrFile_UnMap(BFtFileMapping *inMapping)
{
	BFtFileMapping **p = &mappings;
	while (*p && *p != inMapping) p = &(*p)->next;
	if (*p) *p = inMapping->next;
	if (vita_on_unmap) vita_on_unmap(inMapping->base, inMapping->size);
	vita_mapped_bytes -= inMapping->size;
	sceKernelFreeMemBlock(inMapping->block);
	UUrMemory_Block_Delete(inMapping);
}
