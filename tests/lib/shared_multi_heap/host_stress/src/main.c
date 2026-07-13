/*
 * Copyright (c) 2026 Umwelt
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/multi_heap/shared_multi_heap.h>
#include <zephyr/sys/util.h>

#define HEAP_SIZE (64U * 1024U)
#define REGION_COUNT 4U
#define WORKER_COUNT 8U
#define SLOT_COUNT 16U
#define ITERATION_COUNT 100000U

struct stress_slot {
	uint8_t *ptr;
	size_t size;
	uint8_t pattern;
};

struct stress_context {
	uint32_t random;
	struct stress_slot slots[SLOT_COUNT];
};

struct add_context {
	struct shared_multi_heap_region region;
	int result;
};

static uint8_t heap_memory[HEAP_SIZE] __aligned(64);
static pthread_t workers[WORKER_COUNT];
static struct stress_context contexts[WORKER_COUNT];
static atomic_bool start_workers;
static atomic_uint ready_workers;
static atomic_uint failures;
static atomic_uint init_successes;
static atomic_uint init_already;
static atomic_uint init_failures;

void arch_spin_relax(void)
{
	sched_yield();
}

static uint32_t stress_random(struct stress_context *context)
{
	uint32_t value = context->random;

	value ^= value << 13;
	value ^= value >> 17;
	value ^= value << 5;
	context->random = value;

	return value;
}

static bool pattern_matches(const struct stress_slot *slot, size_t bytes)
{
	for (size_t idx = 0; idx < bytes; idx++) {
		if (slot->ptr[idx] != slot->pattern) {
			return false;
		}
	}

	return true;
}

static void *stress_calloc(size_t count, size_t size)
{
	size_t bytes;
	void *ptr;

	if (size != 0U && count > SIZE_MAX / size) {
		return NULL;
	}

	bytes = count * size;
	ptr = shared_multi_heap_aligned_alloc(SMH_REG_ATTR_EXTERNAL, 16U, bytes);

	if (ptr != NULL) {
		memset(ptr, 0, bytes);
	}

	return ptr;
}

static void *init_worker(void *argument)
{
	int result;

	ARG_UNUSED(argument);
	result = shared_multi_heap_pool_init();
	if (result == 0) {
		atomic_fetch_add_explicit(&init_successes, 1U, memory_order_relaxed);
	} else if (result == -EALREADY) {
		atomic_fetch_add_explicit(&init_already, 1U, memory_order_relaxed);
	} else {
		atomic_fetch_add_explicit(&init_failures, 1U, memory_order_relaxed);
	}

	return NULL;
}

static void *add_worker(void *argument)
{
	struct add_context *context = argument;

	context->result = shared_multi_heap_add(&context->region, NULL);
	return NULL;
}

static bool buffer_is_zero(const uint8_t *ptr, size_t bytes)
{
	for (size_t idx = 0; idx < bytes; idx++) {
		if (ptr[idx] != 0U) {
			return false;
		}
	}

	return true;
}

static void free_slots(struct stress_context *context)
{
	for (size_t idx = 0; idx < SLOT_COUNT; idx++) {
		struct stress_slot *slot = &context->slots[idx];

		if (slot->ptr != NULL) {
			if (!pattern_matches(slot, slot->size)) {
				atomic_fetch_add_explicit(&failures, 1U, memory_order_relaxed);
			}
			shared_multi_heap_free(slot->ptr);
			memset(slot, 0, sizeof(*slot));
		}
	}
}

static void *stress_worker(void *argument)
{
	struct stress_context *context = argument;

	atomic_fetch_add_explicit(&ready_workers, 1U, memory_order_release);
	while (!atomic_load_explicit(&start_workers, memory_order_acquire)) {
		sched_yield();
	}

	for (size_t iteration = 0; iteration < ITERATION_COUNT; iteration++) {
		uint32_t random = stress_random(context);
		struct stress_slot *slot = &context->slots[random % SLOT_COUNT];

		if (slot->ptr == NULL) {
			size_t size = 16U + ((random >> 8) % 241U);
			size_t alignment = 0U;
			bool expect_zero = false;

			switch ((random >> 4) % 3U) {
			case 0:
				alignment = 32U;
				slot->ptr = shared_multi_heap_aligned_alloc(
					SMH_REG_ATTR_EXTERNAL, alignment, size);
				break;
			case 1:
				slot->ptr = shared_multi_heap_alloc(SMH_REG_ATTR_EXTERNAL, size);
				break;
			default:
				alignment = 16U;
				slot->ptr = stress_calloc(1U, size);
				expect_zero = true;
				break;
			}

			if (slot->ptr != NULL) {
				if (alignment != 0U &&
				    ((uintptr_t)slot->ptr & (alignment - 1U)) != 0U) {
					atomic_fetch_add_explicit(&failures, 1U,
								  memory_order_relaxed);
					break;
				}
				if (expect_zero && !buffer_is_zero(slot->ptr, size)) {
					atomic_fetch_add_explicit(&failures, 1U,
								  memory_order_relaxed);
					break;
				}
				slot->size = size;
				slot->pattern = (uint8_t)(random | 1U);
				memset(slot->ptr, slot->pattern, slot->size);
			}
		} else {
			if (!pattern_matches(slot, slot->size)) {
				atomic_fetch_add_explicit(&failures, 1U, memory_order_relaxed);
				break;
			}

			switch ((random >> 4) % 4U) {
			case 0:
			case 1: {
				size_t new_size = 8U + ((random >> 12) % 313U);
				size_t preserved = MIN(slot->size, new_size);
				uint8_t *new_ptr = shared_multi_heap_realloc(
					SMH_REG_ATTR_EXTERNAL, slot->ptr, new_size);

				if (new_ptr != NULL) {
					slot->ptr = new_ptr;
					if (!pattern_matches(slot, preserved)) {
						atomic_fetch_add_explicit(
							&failures, 1U, memory_order_relaxed);
						iteration = ITERATION_COUNT;
						break;
					}
					slot->size = new_size;
					slot->pattern = (uint8_t)(random | 1U);
					memset(slot->ptr, slot->pattern, slot->size);
				}
				break;
			}
			case 2:
				shared_multi_heap_free(slot->ptr);
				memset(slot, 0, sizeof(*slot));
				break;
			default:
				break;
			}
		}

		if ((iteration & 0xffU) == 0U) {
			sched_yield();
		}
	}

	free_slots(context);
	return NULL;
}

int main(void)
{
	struct add_context add_contexts[REGION_COUNT];

	for (size_t idx = 0; idx < WORKER_COUNT; idx++) {
		if (pthread_create(&workers[idx], NULL, init_worker, NULL) != 0) {
			fprintf(stderr, "init pthread_create failed\n");
			return 1;
		}
	}

	for (size_t idx = 0; idx < WORKER_COUNT; idx++) {
		if (pthread_join(workers[idx], NULL) != 0) {
			fprintf(stderr, "init pthread_join failed\n");
			return 1;
		}
	}

	if (atomic_load(&init_successes) != 1U ||
	    atomic_load(&init_already) != WORKER_COUNT - 1U ||
	    atomic_load(&init_failures) != 0U) {
		fprintf(stderr, "concurrent shared multi heap init failed\n");
		return 1;
	}

	for (size_t idx = 0; idx < REGION_COUNT; idx++) {
		add_contexts[idx].region.attr = SMH_REG_ATTR_EXTERNAL;
		add_contexts[idx].region.addr =
			(uintptr_t)&heap_memory[idx * (HEAP_SIZE / REGION_COUNT)];
		add_contexts[idx].region.size = HEAP_SIZE / REGION_COUNT;
		add_contexts[idx].result = -1;
		if (pthread_create(&workers[idx], NULL, add_worker, &add_contexts[idx]) != 0) {
			fprintf(stderr, "add pthread_create failed\n");
			return 1;
		}
	}

	for (size_t idx = 0; idx < REGION_COUNT; idx++) {
		if (pthread_join(workers[idx], NULL) != 0) {
			fprintf(stderr, "add pthread_join failed\n");
			return 1;
		}
		if (add_contexts[idx].result != 0) {
			fprintf(stderr, "concurrent shared multi heap add failed\n");
			return 1;
		}
	}

	atomic_store(&start_workers, false);
	atomic_store(&ready_workers, 0U);
	atomic_store(&failures, 0U);

	for (size_t idx = 0; idx < WORKER_COUNT; idx++) {
		memset(&contexts[idx], 0, sizeof(contexts[idx]));
		contexts[idx].random = 0x9e3779b9U ^ (uint32_t)idx;
		if (pthread_create(&workers[idx], NULL, stress_worker, &contexts[idx]) != 0) {
			fprintf(stderr, "pthread_create failed\n");
			return 1;
		}
	}

	while (atomic_load_explicit(&ready_workers, memory_order_acquire) != WORKER_COUNT) {
		sched_yield();
	}
	atomic_store_explicit(&start_workers, true, memory_order_release);

	for (size_t idx = 0; idx < WORKER_COUNT; idx++) {
		if (pthread_join(workers[idx], NULL) != 0) {
			fprintf(stderr, "pthread_join failed\n");
			return 1;
		}
	}

	unsigned int failure_count = atomic_load(&failures);

	if (failure_count != 0U) {
		fprintf(stderr, "shared multi heap stress failed: failures=%u\n", failure_count);
		return 1;
	}

	printf("shared multi heap stress passed: workers=%u iterations=%u operations=%u\n",
	       WORKER_COUNT, ITERATION_COUNT, WORKER_COUNT * ITERATION_COUNT);
	return 0;
}
