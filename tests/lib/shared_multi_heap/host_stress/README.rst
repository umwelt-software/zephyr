Shared multi-heap host stress
#############################

This native pthread test compiles the Zephyr ``sys_heap``, ``sys_multi_heap``,
and ``shared_multi_heap`` implementations directly. It covers concurrent pool
initialization, concurrent region registration, allocation, 16-byte aligned
allocation and calloc behavior used by the Espressif heap adapter,
reallocation, and free.

Run it with:

.. code-block:: console

   cmake -S tests/lib/shared_multi_heap/host_stress -B /tmp/shared-multi-heap-stress
   cmake --build /tmp/shared-multi-heap-stress
   ctest --test-dir /tmp/shared-multi-heap-stress --output-on-failure

The test validates synchronization between threads or SMP CPUs in one Zephyr
image. It does not model synchronization between independent AMP images.
