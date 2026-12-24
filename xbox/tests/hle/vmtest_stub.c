/* replaces SDL_Init in the test link: there is no USB or AC97 hardware here, so
   exercise the real fault handler of the Xbox build instead */
#include "xb_vm.h"
#include "xb_main.h"
#include <string.h>
void xb_log(const char *, ...);
static __attribute__((noinline)) float keep(float a) { return a * 1.5f + 2.0f; }
static int t(void *u)
{
	uint32_t size, i, bad = 0; XbVmStats s;
	const uint32_t *p = xb_vm_map_file("D:\\test.raw", &size);
	char copy[50000];
	if (!p) { xb_log("VMTEST: map failed"); return 0; }
	xb_vm_set_cache_size(1024 * 1024);
	for (i = 0; i < size / 4; i++) { float x = keep((float)i); if (p[i] != (i * 2654435761u ^ 0x5bd1e995)) bad++; if (x != keep((float)i)) bad++; }
	((uint32_t *)p)[5000] = 77;
	for (i = 0; i < size / 4; i += 1024) if (p[i] == 1) bad++;
	memcpy(copy, (char *)p + 16000, sizeof copy);
	if (memcmp(copy, (char *)p + 16000, sizeof copy)) bad++;
	if (p[5000] != 77) bad++;
	xb_vm_get_stats(&s);
	xb_log("VMTEST: %u KB through a 1 MB cache, %u errors, %u faults, %u reads", size / 1024, bad, s.faults, s.reads);
	xb_vm_unmap((void *)p);
	return 0;
}
int SDL_Init(unsigned f) { xb_guarded_call(t, 0); return 0; }
