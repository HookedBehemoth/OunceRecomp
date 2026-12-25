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
/* the same at a fixed address (page-aligned): OS_EFAIL when anything is mapped in [addr, addr + size) */
int os_cpu_mapping_reserve_at(os_cpu_mapping *mapping, uint64_t addr, size_t size);
int os_cpu_mapping_commit(os_cpu_mapping *mapping, size_t offset, size_t size);
void os_cpu_mapping_discard(void *p, size_t n);
uint64_t os_cpu_mapping_resident(const os_cpu_mapping *mapping);
void os_cpu_mapping_release(os_cpu_mapping *mapping);
/* [p, p + n) (page-aligned, inside a mapping) given this access: none (a stray use faults), read only (a write faults),
   or read and write again. OS_OK or OS_EFAIL. */
enum { OS_CPU_NO_ACCESS = 0, OS_CPU_READ = 1, OS_CPU_READ_WRITE = 3 };
int os_cpu_mapping_protect(void *p, size_t n, int access);

/* Automatic OS dirty-page watch over a page-aligned host mapping [base, base + size).
   os_mem_watch arms write tracking (all pages start clean); os_mem_written returns contiguous dirty byte runs
   [off_lo, off_hi) relative to base and atomically re-arms those pages; os_mem_unwatch removes tracking. */
int os_mem_watch(void *base, size_t size);
int os_mem_unwatch(void *base, size_t size);
long os_mem_written(void *base, size_t size, uint64_t (*runs)[2], size_t max);
/* Tests only, before the first os_mem_watch: the fallback watch instead of the OS's own (Linux: mprotect + write
   faults instead of userfaultfd), with budget (when not 0) writable pages before a fault opens a 64-page block.
   OS_EINVAL once the watch is in use, or where the OS has no fallback (Windows). */
int os_mem_watch_test_fallback(size_t budget);

#ifdef __cplusplus
}
#endif
#endif
