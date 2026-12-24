/* Demand-paged file mappings. See xb_vm.h.

   Every block is in one of these states:
     OUT      not in memory; touching it faults and reads it from disk
     ACTIVE   in memory, readable
     STANDBY  in memory, but access is disabled. Touching it faults, which tells
              us that it is still in use, and it becomes ACTIVE again at no cost
     PINNED   the engine wrote to it, so it can never be dropped
   Blocks enter ACTIVE at the tail, get demoted to STANDBY from the head, and
   the oldest STANDBY block is the one that is evicted. */
#include "xb_vm.h"
#include "xb_vm_os.h"
#include <stdlib.h>
#include <string.h>

#define MAX_MAPS 16
#define NIL 0xFFFFFFFFu

enum { ST_OUT, ST_ACTIVE, ST_STANDBY, ST_PINNED };
enum { L_ACTIVE, L_STANDBY, L_COUNT };

typedef struct { uint32_t prev, next; uint8_t state; uint8_t map; } Block;

typedef struct {
	uint8_t *base;
	uint32_t size, blocks;
	XbOsFile file;
	Block   *blk;
} Map;

/* A list node is identified by (map << 24 | block index). */
#define ID(m, b)  (((uint32_t)(m) << 24) | (b))
#define NODE(id)  (&maps[(id) >> 24].blk[(id) & 0xFFFFFF])

static Map maps[MAX_MAPS];
static struct { uint32_t head, tail, count; } lists[L_COUNT] = { { NIL, NIL, 0 }, { NIL, NIL, 0 } };
static uint8_t loading[XB_VM_BLOCK] __attribute__((aligned(64)));   /* used with the lock held */
static uint32_t pinned, max_blocks = 8 * 1024 * 1024 / XB_VM_BLOCK;
static XbVmStats stats;

void (*xb_vm_on_unmap)(const void *base, uint32_t size) = NULL;

static void list_remove(int l, uint32_t id)
{
	Block *b = NODE(id);
	if (b->prev != NIL) NODE(b->prev)->next = b->next; else lists[l].head = b->next;
	if (b->next != NIL) NODE(b->next)->prev = b->prev; else lists[l].tail = b->prev;
	lists[l].count--;
}

static void list_append(int l, uint32_t id)
{
	Block *b = NODE(id);
	b->next = NIL;
	b->prev = lists[l].tail;
	if (b->prev != NIL) NODE(b->prev)->next = id; else lists[l].head = id;
	lists[l].tail = id;
	lists[l].count++;
}

static void *block_ptr(uint32_t id) { return maps[id >> 24].base + (id & 0xFFFFFF) * XB_VM_BLOCK; }

static uint32_t resident(void) { return lists[L_ACTIVE].count + lists[L_STANDBY].count + pinned; }

static void demote_one(void)
{
	uint32_t id = lists[L_ACTIVE].head;
	list_remove(L_ACTIVE, id);
	xb_os_protect(block_ptr(id), XB_VM_BLOCK, XB_PROT_NONE);
	NODE(id)->state = ST_STANDBY;
	list_append(L_STANDBY, id);
}

static int evict_one(void)
{
	uint32_t id;
	if (lists[L_STANDBY].count == 0) {
		/* keep the block that was loaded last: an instruction can straddle two */
		if (lists[L_ACTIVE].count <= 2) return 0;
		demote_one();
	}
	id = lists[L_STANDBY].head;
	list_remove(L_STANDBY, id);
	xb_os_decommit(block_ptr(id), XB_VM_BLOCK);
	NODE(id)->state = ST_OUT;
	stats.evictions++;
	return 1;
}

/* Keep the oldest quarter of the cache on standby once it fills up. */
static void balance(void)
{
	uint32_t want = max_blocks / 4;
	if (resident() < max_blocks - want) return;
	while (lists[L_STANDBY].count < want && lists[L_ACTIVE].count > 2) demote_one();
}

int xb_vm_fault(void *address, int is_write)
{
	uint8_t *a = address;
	int m, ok = 0;

	xb_os_lock();
	for (m = 0; m < MAX_MAPS; m++)
		if (maps[m].base && a >= maps[m].base && a < maps[m].base + maps[m].blocks * XB_VM_BLOCK) break;

	if (m < MAX_MAPS) {
		uint32_t bi = (uint32_t)(a - maps[m].base) / XB_VM_BLOCK, id = ID(m, bi);
		Block *b = NODE(id);
		void *p = block_ptr(id);

		stats.faults++;
		if (b->state == ST_OUT) {
			uint32_t off = bi * XB_VM_BLOCK, n = maps[m].size - off;
			if (n > XB_VM_BLOCK) n = XB_VM_BLOCK;
			while (resident() >= max_blocks && evict_one()) {}
			/* Another thread can use the block without a fault from the moment that
			   it is committed. So have the data ready by then: reading takes
			   milliseconds, copying does not. */
			ok = xb_os_read(maps[m].file, off, loading, n);
			if (ok) {
				while (!(ok = xb_os_commit(p, XB_VM_BLOCK)) && evict_one()) {}
				if (ok) memcpy(p, loading, n);
			}
			if (ok) {
				stats.reads++;
				xb_os_protect(p, XB_VM_BLOCK, XB_PROT_READ);
				b->state = ST_ACTIVE;
				list_append(L_ACTIVE, id);
			}
		} else if (b->state == ST_STANDBY) {
			stats.soft_faults++;
			list_remove(L_STANDBY, id);
			xb_os_protect(p, XB_VM_BLOCK, XB_PROT_READ);
			b->state = ST_ACTIVE;
			list_append(L_ACTIVE, id);
			ok = 1;
		} else {
			/* Another thread brought it in meanwhile, or this is a write. */
			ok = 1;
		}

		if (ok && is_write && b->state == ST_ACTIVE) {
			list_remove(L_ACTIVE, id);
			b->state = ST_PINNED;
			pinned++;
			xb_os_protect(p, XB_VM_BLOCK, XB_PROT_WRITE);
		}
		if (ok) balance();
	}
	xb_os_unlock();
	return ok;
}

void *xb_vm_map_file(const char *path, uint32_t *out_size)
{
	uint32_t size, i;
	int m;
	Map *map;
	XbOsFile f = xb_os_open(path, &size);
	if (!f) return NULL;

	xb_os_lock();
	for (m = 0; m < MAX_MAPS && maps[m].base; m++) {}
	if (m == MAX_MAPS || size == 0) goto fail;
	map = &maps[m];
	map->blocks = (size + XB_VM_BLOCK - 1) / XB_VM_BLOCK;
	map->blk = malloc(map->blocks * sizeof(Block));
	if (!map->blk) goto fail;
	for (i = 0; i < map->blocks; i++) { map->blk[i].state = ST_OUT; map->blk[i].prev = map->blk[i].next = NIL; }
	map->size = size;
	map->file = f;
	map->base = xb_os_reserve(map->blocks * XB_VM_BLOCK);
	if (!map->base) { free(map->blk); map->blk = NULL; goto fail; }
	xb_os_unlock();
	*out_size = size;
	return map->base;

fail:
	xb_os_unlock();
	xb_os_close(f);
	return NULL;
}

void xb_vm_unmap(void *base)
{
	int m;
	uint32_t i;
	for (m = 0; m < MAX_MAPS && maps[m].base != base; m++) {}
	if (!base || m == MAX_MAPS) return;

	/* not under our lock: the callback may wait for a thread that is faulting */
	if (xb_vm_on_unmap) xb_vm_on_unmap(base, maps[m].size);

	xb_os_lock();
	for (i = 0; i < maps[m].blocks; i++) {
		Block *b = &maps[m].blk[i];
		if (b->state == ST_ACTIVE) list_remove(L_ACTIVE, ID(m, i));
		else if (b->state == ST_STANDBY) list_remove(L_STANDBY, ID(m, i));
		else if (b->state == ST_PINNED) pinned--;
	}
	xb_os_release(maps[m].base, maps[m].blocks * XB_VM_BLOCK);
	xb_os_close(maps[m].file);
	free(maps[m].blk);
	maps[m].blk = NULL;
	maps[m].base = NULL;
	xb_os_unlock();
}

void xb_vm_set_cache_size(uint32_t bytes)
{
	xb_os_lock();
	max_blocks = bytes / XB_VM_BLOCK;
	if (max_blocks < 16) max_blocks = 16;
	while (resident() > max_blocks && evict_one()) {}
	xb_os_unlock();
}

void xb_vm_get_stats(XbVmStats *out)
{
	xb_os_lock();
	*out = stats;
	out->blocks_resident = resident();
	out->blocks_max = max_blocks;
	xb_os_unlock();
}
