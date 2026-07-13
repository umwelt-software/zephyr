/*
 * Copyright (c) 2021 Carlo Caione, <ccaione@baylibre.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>

#include <zephyr/spinlock.h>
#include <zephyr/sys/sys_heap.h>
#include <zephyr/sys/multi_heap.h>

#include <zephyr/multi_heap/shared_multi_heap.h>

static struct sys_multi_heap shared_multi_heap;
static struct k_spinlock shared_multi_heap_lock;
static bool shared_multi_heap_initialized;

static struct {
	struct sys_heap heap_pool[MAX_MULTI_HEAPS];
	unsigned int heap_cnt;
} smh_data[MAX_SHARED_MULTI_HEAP_ATTR];

static void *smh_choice(struct sys_multi_heap *mheap, void *cfg, size_t align, size_t size)
{
	struct sys_heap *h;
	enum shared_multi_heap_attr attr;
	void *block;

	(void)mheap;
	attr = (enum shared_multi_heap_attr)(long) cfg;

	if (attr >= MAX_SHARED_MULTI_HEAP_ATTR || size == 0) {
		return NULL;
	}

	/* Set in case the user requested a non-existing attr */
	block = NULL;

	for (size_t hdx = 0; hdx < smh_data[attr].heap_cnt; hdx++) {
		h = &smh_data[attr].heap_pool[hdx];

		if (h->heap == NULL) {
			return NULL;
		}

		block = sys_heap_aligned_alloc(h, align, size);
		if (block != NULL) {
			break;
		}
	}

	return block;
}

int shared_multi_heap_add(struct shared_multi_heap_region *region, void *user_data)
{
	enum shared_multi_heap_attr attr;
	struct sys_heap *h;
	unsigned int slot;
	k_spinlock_key_t key;
	int ret = 0;

	attr = region->attr;

	if (attr >= MAX_SHARED_MULTI_HEAP_ATTR) {
		return -EINVAL;
	}

	key = k_spin_lock(&shared_multi_heap_lock);

	/* No more heaps available */
	if (smh_data[attr].heap_cnt >= MAX_MULTI_HEAPS) {
		ret = -ENOMEM;
		goto out;
	}

	slot = smh_data[attr].heap_cnt;
	h = &smh_data[attr].heap_pool[slot];

	sys_heap_init(h, (void *) region->addr, region->size);
	sys_multi_heap_add_heap(&shared_multi_heap, h, user_data);

	smh_data[attr].heap_cnt++;

out:
	k_spin_unlock(&shared_multi_heap_lock, key);
	return ret;
}

void shared_multi_heap_free(void *block)
{
	k_spinlock_key_t key = k_spin_lock(&shared_multi_heap_lock);

	sys_multi_heap_free(&shared_multi_heap, block);
	k_spin_unlock(&shared_multi_heap_lock, key);
}

void *shared_multi_heap_alloc(enum shared_multi_heap_attr attr, size_t bytes)
{
	k_spinlock_key_t key;
	void *block;

	if (attr >= MAX_SHARED_MULTI_HEAP_ATTR) {
		return NULL;
	}

	key = k_spin_lock(&shared_multi_heap_lock);
	block = sys_multi_heap_alloc(&shared_multi_heap, (void *)(long) attr, bytes);

	k_spin_unlock(&shared_multi_heap_lock, key);
	return block;
}

void *shared_multi_heap_realloc(enum shared_multi_heap_attr attr, void *ptr, size_t bytes)
{
	k_spinlock_key_t key;
	void *block;

	if (attr >= MAX_SHARED_MULTI_HEAP_ATTR) {
		return NULL;
	}

	key = k_spin_lock(&shared_multi_heap_lock);
	block = sys_multi_heap_aligned_realloc(&shared_multi_heap, (void *)(long) attr,
					       ptr, 0, bytes);

	k_spin_unlock(&shared_multi_heap_lock, key);
	return block;
}

void *shared_multi_heap_aligned_alloc(enum shared_multi_heap_attr attr,
				      size_t align, size_t bytes)
{
	k_spinlock_key_t key;
	void *block;

	if (attr >= MAX_SHARED_MULTI_HEAP_ATTR) {
		return NULL;
	}

	key = k_spin_lock(&shared_multi_heap_lock);
	block = sys_multi_heap_aligned_alloc(&shared_multi_heap, (void *)(long) attr,
					     align, bytes);

	k_spin_unlock(&shared_multi_heap_lock, key);
	return block;
}

int shared_multi_heap_pool_init(void)
{
	k_spinlock_key_t key;
	int ret = 0;

	key = k_spin_lock(&shared_multi_heap_lock);

	if (shared_multi_heap_initialized) {
		ret = -EALREADY;
		goto out;
	}

	sys_multi_heap_init(&shared_multi_heap, smh_choice);
	shared_multi_heap_initialized = true;

out:
	k_spin_unlock(&shared_multi_heap_lock, key);
	return ret;
}
