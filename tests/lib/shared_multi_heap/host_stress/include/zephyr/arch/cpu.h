/* SPDX-License-Identifier: Apache-2.0 */

#ifndef ZEPHYR_TESTS_LIB_SHARED_MULTI_HEAP_HOST_STRESS_ARCH_CPU_H_
#define ZEPHYR_TESTS_LIB_SHARED_MULTI_HEAP_HOST_STRESS_ARCH_CPU_H_

#include <stdbool.h>

#include <zephyr/toolchain.h>
#include <zephyr/sys/util.h>

static ALWAYS_INLINE unsigned int arch_irq_lock(void)
{
	return 0U;
}

static ALWAYS_INLINE void arch_irq_unlock(unsigned int key)
{
	ARG_UNUSED(key);
}

static ALWAYS_INLINE bool arch_irq_unlocked(unsigned int key)
{
	ARG_UNUSED(key);
	return true;
}

void arch_spin_relax(void);

#endif
