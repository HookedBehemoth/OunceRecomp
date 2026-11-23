/* Linux implementation of host-native CPU mappings (os_guest.h). No fixed address is requested and each mapping is
   independent; MAP_NORESERVE demand-pages on first touch and MADV_DONTNEED returns pages to zeroed state. */
#define _GNU_SOURCE
#if defined(__linux__)
#include "os_guest.h"
#include "os.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

int os_cpu_mapping_reserve(os_cpu_mapping *mapping, size_t size, size_t alignment) {
    if (!mapping || !size || alignment < 1 || (alignment & (alignment - 1))) return OS_EINVAL;
    if (alignment < 4096) alignment = 4096;
    if (size > SIZE_MAX - 4095) return OS_EINVAL;
    const size_t rounded = (size + 4095) & ~(size_t)4095;
    if (rounded > SIZE_MAX - alignment) return OS_EINVAL;
    const size_t allocation_size = rounded + alignment - 4096;
    void *allocation = mmap(NULL, allocation_size, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (allocation == MAP_FAILED) return errno == ENOMEM ? OS_ENOMEM : OS_EFAIL;
    void *p = (void *)(((uintptr_t)allocation + alignment - 1) & ~(uintptr_t)(alignment - 1));
    madvise(allocation, allocation_size, MADV_NOHUGEPAGE);
    madvise(allocation, allocation_size, MADV_DONTDUMP);
    mapping->data = p;
    mapping->size = rounded;
    mapping->allocation = allocation;
    mapping->allocation_size = allocation_size;
    return OS_OK;
}

int os_cpu_mapping_commit(os_cpu_mapping *mapping, size_t offset, size_t size) {
    if (!mapping || offset > mapping->size || size > mapping->size - offset) return OS_EINVAL;
    return OS_OK; /* MAP_NORESERVE mappings commit on first touch. */
}

void os_cpu_mapping_discard(void *p, size_t n) {
    if (!p || !n) return;
    uintptr_t lo = ((uintptr_t)p + 4095) & ~(uintptr_t)4095;
    uintptr_t hi = ((uintptr_t)p + n) & ~(uintptr_t)4095;
    if (hi > lo) madvise((void *)lo, (size_t)(hi - lo), MADV_DONTNEED);
}

uint64_t os_cpu_mapping_resident(const os_cpu_mapping *mapping) {
    if (!mapping || !mapping->data || !mapping->size) return 0;
    const size_t pages = mapping->size >> 12;
    unsigned char *resident = calloc(pages ? pages : 1, 1);
    uint64_t bytes = 0;
    if (!resident) return 0;
    if (mincore(mapping->data, mapping->size, resident) == 0)
        for (size_t i = 0; i < pages; i++) if (resident[i] & 1) bytes += 4096;
    free(resident);
    return bytes;
}

void os_cpu_mapping_release(os_cpu_mapping *mapping) {
    if (mapping && mapping->allocation) munmap(mapping->allocation, mapping->allocation_size);
    if (mapping) memset(mapping, 0, sizeof *mapping);
}
#endif
