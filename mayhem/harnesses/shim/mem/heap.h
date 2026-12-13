/*
 * Host shim for bdk/mem/heap.h (mayhem harness build only).
 * The firmware heap declares malloc(u32)/calloc(u32,u32), which clash with
 * libc's size_t prototypes on a 64-bit host. Here the bdk names map onto a
 * thin tracker over libc's heap (so ASan still sees every allocation): like
 * the firmware heap, which starts empty on every boot, the harness releases
 * whatever a parse left allocated with hk_heap_reset() after each input.
 */
#ifndef _HEAP_H_
#define _HEAP_H_
#include <stdlib.h>
#include <string.h>
#include <utils/types.h>
typedef struct _hnode
{
	int used;
	u32 size;
	struct _hnode *prev;
	struct _hnode *next;
	u32 align[4];
} hnode_t;

typedef struct _heap
{
	void *start;
	hnode_t *first;
	hnode_t *last;
} heap_t;

void *hk_malloc(size_t size);
void *hk_calloc(size_t num, size_t size);
void *hk_zalloc(size_t size);
void  hk_free(void *buf);
void  hk_heap_reset(void);
#define malloc hk_malloc
#define calloc hk_calloc
#define zalloc hk_zalloc
#define free   hk_free
#endif
