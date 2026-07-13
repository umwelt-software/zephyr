# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
project(shared_multi_heap_host_stress C)

find_package(Threads REQUIRED)
enable_testing()

set(ZEPHYR_BASE "${CMAKE_CURRENT_LIST_DIR}/../../../..")

add_executable(shared_multi_heap_host_stress
  src/main.c
  ${ZEPHYR_BASE}/lib/heap/heap.c
  ${ZEPHYR_BASE}/lib/heap/multi_heap.c
  ${ZEPHYR_BASE}/lib/heap/shared_multi_heap.c
)

target_include_directories(shared_multi_heap_host_stress BEFORE PRIVATE
  include
  ${ZEPHYR_BASE}/include
  ${ZEPHYR_BASE}/lib/heap
)

target_compile_definitions(shared_multi_heap_host_stress PRIVATE
  CONFIG_ARCH_POSIX=1
  CONFIG_ATOMIC_OPERATIONS_BUILTIN=1
  CONFIG_MP_MAX_NUM_CPUS=4
  CONFIG_SMP=1
  CONFIG_SYS_HEAP_ALLOC_LOOPS=3
  CONFIG_SYS_HEAP_ARRAY_SIZE=0
  CONFIG_SYS_HEAP_BIG_ONLY=0
  CONFIG_SYS_HEAP_HARDENING_LEVEL=2
  CONFIG_SYS_HEAP_LOG_LEVEL=0
  CONFIG_SYS_HEAP_SMALL_ONLY=0
)

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  target_compile_definitions(shared_multi_heap_host_stress PRIVATE CONFIG_64BIT=1)
endif()

target_compile_options(shared_multi_heap_host_stress PRIVATE
  -Wall
  -Wextra
  -Wshadow
)

target_link_libraries(shared_multi_heap_host_stress PRIVATE Threads::Threads)

add_test(NAME shared_multi_heap_host_stress COMMAND shared_multi_heap_host_stress)
