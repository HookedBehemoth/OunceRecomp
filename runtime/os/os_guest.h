/* Host-native CPU mappings used by the runtime memory manager.
   Every reserve asks the OS for an independent, zero-filled mapping at an OS-chosen native virtual address. */
#ifndef OUNCE_OS_GUEST_H
#define OUNCE_OS_GUEST_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct os_cpu_mapping {
    void *data;
    size_t size;
    void *allocation;
    size_t allocation_size;
} os_cpu_mapping;

int os_cpu_mapping_reserve(os_cpu_mapping *mapping, size_t size, size_t alignment);
int os_cpu_mapping_commit(os_cpu_mapping *mapping, size_t offset, size_t size);
void os_cpu_mapping_discard(void *p, size_t n);
uint64_t os_cpu_mapping_resident(const os_cpu_mapping *mapping);
void os_cpu_mapping_release(os_cpu_mapping *mapping);

#ifdef __cplusplus
}
#endif
#endif
