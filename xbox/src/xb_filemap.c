/* BFrFile_Map for Xbox. level*.raw is demand-paged; everything else is patched
   in place by the engine and has to be in memory completely. */
#include "BFW.h"
#include "BFW_FileManager.h"
#include "xb_vm.h"
#include "xb_vm_os.h"
#include "xb_main.h"

struct BFtFileMapping { void *base; UUtBool paged; };

UUtError BFrFile_Map(BFtFileRef *inFileRef, UUtUns32 inOffset, BFtFileMapping **outMapping, void **outPtr, UUtUns32 *outSize)
{
	char path[260];
	size_t len = strlen(inFileRef->name);
	BFtFileMapping *m;

	*outMapping = NULL; *outPtr = NULL; *outSize = 0;
	if (inOffset != 0) return UUcError_Generic; /* nothing in the game does this */
	if (!xb_resolve_existing(inFileRef->name, path, sizeof(path))) return BFcError_FileNotFound;
	m = UUrMemory_Block_New(sizeof(*m));
	if (!m) return UUcError_OutOfMemory;

	m->paged = len > 4 && strcasecmp(inFileRef->name + len - 4, ".raw") == 0;
	if (m->paged) {
		m->base = xb_vm_map_file(path, outSize);
	} else {
		uint32_t size = 0, off;
		XbOsFile f = xb_os_open(path, &size);
		m->base = NULL;
		if (f && size) {
			m->base = xb_vm_reserve(size);
			if (m->base && !xb_vm_commit(m->base, size)) { xb_vm_release(m->base); m->base = NULL; }
			for (off = 0; m->base && off < size; off += 256 * 1024) {
				uint32_t n = UUmMin(size - off, 256 * 1024);
				if (!xb_os_read(f, off, (char *)m->base + off, n)) { xb_vm_release(m->base); m->base = NULL; }
			}
		}
		if (f) xb_os_close(f);
		*outSize = size;
	}
	if (!m->base) {
		xb_log("[map] could not map %s (%u bytes)", path, (unsigned)*outSize);
		xb_log_memory("map failure");
		UUrMemory_Block_Delete(m);
		return UUcError_OutOfMemory;
	}
	xb_log("[map] %s: %u KB%s", path, (unsigned)(*outSize / 1024), m->paged ? " (paged)" : "");
	xb_log_memory("after map");
	*outPtr = m->base;
	*outMapping = m;
	return UUcError_None;
}

void BFrFile_UnMap(BFtFileMapping *inMapping)
{
	if (inMapping->paged) xb_vm_unmap(inMapping->base);
	else xb_vm_release(inMapping->base);
	UUrMemory_Block_Delete(inMapping);
}
