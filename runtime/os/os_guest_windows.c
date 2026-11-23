/* Windows implementation of host-native CPU mappings (os_guest.h). */
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "os_guest.h"
#include "os.h"
#include <string.h>
#include <windows.h>

int os_cpu_mapping_reserve(os_cpu_mapping *mapping, size_t size, size_t alignment) {
    if (!mapping || !size || alignment < 1 || (alignment & (alignment - 1))) return OS_EINVAL;
    if (alignment < 0x10000) alignment = 0x10000;
    const size_t rounded = (size + 4095) & ~(size_t)4095;
    const size_t extra = alignment > 0x10000 ? alignment - 0x10000 : 0;
    const size_t alloc_size = rounded + extra;
    void *allocation = VirtualAlloc(NULL, alloc_size, MEM_RESERVE, PAGE_READWRITE);
    if (!allocation)
        return GetLastError() == ERROR_NOT_ENOUGH_MEMORY || GetLastError() == ERROR_COMMITMENT_LIMIT ? OS_ENOMEM : OS_EFAIL;
    void *p = (void *)(((uintptr_t)allocation + alignment - 1) & ~(uintptr_t)(alignment - 1));
    mapping->data = p;
    mapping->size = rounded;
    mapping->allocation = allocation;
    mapping->allocation_size = alloc_size;
    return OS_OK;
}

int os_cpu_mapping_commit(os_cpu_mapping *mapping, size_t offset, size_t size) {
    if (!mapping || offset > mapping->size || size > mapping->size - offset) return OS_EINVAL;
    if (!size) return OS_OK;
    MEMORY_BASIC_INFORMATION mi;
    const uintptr_t end = (uintptr_t)mapping->data + offset + size;
    for (uintptr_t p = (uintptr_t)mapping->data + offset; p < end;) {
        if (!VirtualQuery((void *)p, &mi, sizeof mi)) return OS_EFAIL;
        uintptr_t run_end = (uintptr_t)mi.BaseAddress + mi.RegionSize;
        if (run_end > end) run_end = end;
        if (mi.State == MEM_RESERVE && !VirtualAlloc((void *)p, run_end - p, MEM_COMMIT, PAGE_READWRITE))
            return GetLastError() == ERROR_NOT_ENOUGH_MEMORY || GetLastError() == ERROR_COMMITMENT_LIMIT ? OS_ENOMEM : OS_EFAIL;
        p = run_end;
    }
    return OS_OK;
}

void os_cpu_mapping_discard(void *p, size_t n) {
    if (!p || !n) return;
    const uintptr_t lo = ((uintptr_t)p + 4095) & ~(uintptr_t)4095;
    const uintptr_t hi = ((uintptr_t)p + n) & ~(uintptr_t)4095;
    if (hi <= lo) return;
    VirtualFree((void *)lo, hi - lo, MEM_DECOMMIT);
    VirtualAlloc((void *)lo, hi - lo, MEM_COMMIT, PAGE_READWRITE);
}

uint64_t os_cpu_mapping_resident(const os_cpu_mapping *mapping) {
    (void)mapping;
    return 0;
}

void os_cpu_mapping_release(os_cpu_mapping *mapping) {
    if (mapping && mapping->allocation) VirtualFree(mapping->allocation, 0, MEM_RELEASE);
    if (mapping) memset(mapping, 0, sizeof *mapping);
}
#endif
