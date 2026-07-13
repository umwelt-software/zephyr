/* SPDX-License-Identifier: Apache-2.0 */

#ifndef ZEPHYR_TESTS_LIB_SHARED_MULTI_HEAP_HOST_STRESS_LOG_H_
#define ZEPHYR_TESTS_LIB_SHARED_MULTI_HEAP_HOST_STRESS_LOG_H_

#include <stdio.h>

#define LOG_MODULE_REGISTER(...)
#define LOG_ERR(...)                    \
	do {                             \
		fprintf(stderr, __VA_ARGS__); \
		fputc('\n', stderr);         \
	} while (0)

#endif
