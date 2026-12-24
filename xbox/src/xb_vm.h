/* Virtual memory tricks that let Oni fit in 64 MB. */
#ifndef XB_VM_H
#define XB_VM_H
#include <stddef.h>
#include <stdint.h>

/* ---- demand-paged, read-mostly file mappings (used for level*.raw) ----
   Address space is reserved for the whole file, and XB_VM_BLOCK sized pieces
   are read from disk when they are first touched. All mappings share one cache;
   the least recently used blocks are dropped when it is full. */
#define XB_VM_BLOCK (16 * 1024)

void *xb_vm_map_file(const char *path, uint32_t *out_size);
void  xb_vm_unmap(void *base);

/* Called by the page fault handler. Returns nonzero if the fault was ours and
   the access can be retried. */
int   xb_vm_fault(void *address, int is_write);

/* Called just before a mapping goes away, so that nobody keeps reading it. */
extern void (*xb_vm_on_unmap)(const void *base, uint32_t size);

typedef struct { uint32_t faults, soft_faults, reads, evictions, blocks_resident, blocks_max; } XbVmStats;
void  xb_vm_get_stats(XbVmStats *out);
void  xb_vm_set_cache_size(uint32_t bytes);

/* ---- plain memory ---- */
void *xb_vm_reserve(uint32_t size);              /* address space only  */
int   xb_vm_commit(void *p, uint32_t size);      /* back it with memory */
void  xb_vm_release(void *p);

#endif
