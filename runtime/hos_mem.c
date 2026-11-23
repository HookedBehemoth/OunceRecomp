/* Native host memory manager: independent OS mappings for the system region, heap, VAMM region, and address regions.
   Every address returned to guest code is a real native host pointer (no fixed guest window, no translation layer). */
#include "hos.h"
#include "hos_ledger.h"
#include "os_guest.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static os_mutex lock = OS_MUTEX_INIT;
#define LOCK() os_mutex_lock(&lock)
#define UNLOCK() os_mutex_unlock(&lock)

#define HOS_SYS_BYTES  (96ULL << 20)    /* 96 MiB system region (main stack, TLS, TLR, host objects) */
#define HOS_VAMM_BYTES (32ULL << 30)    /* 32 GiB virtual reservation for Switch 2 VAMM (GetInfo 29/30) */
#define HOS_HEAP_MIN   (16ULL << 30)    /* 16 GiB virtual reservation for SetMemoryHeapSize */

uint64_t hos_heap_base, hos_heap_cap, hos_heap_size, hos_heap_used, hos_total_memory, hos_program_size;
uint64_t hos_sys_base, hos_sys_size, hos_vamm_base, hos_vamm_size;

static os_cpu_mapping sys_map, heap_map, vamm_map;
static uint64_t sys_used;

static os_cpu_mapping *regions;
static int nregions, capregions;

static int in_mapping(const os_cpu_mapping *m, uintptr_t a, size_t n) {
    if (!m->data || !m->size) return 0;
    const uintptr_t lo = (uintptr_t)m->data;
    return a >= lo && a - lo <= m->size && n <= m->size - (a - lo);
}

void hos_mem_init(uint64_t image_end) {
    hos_program_size = image_end - hos_image_base;
    const uint64_t mb = (uint64_t)setting_int(SET_MEMORY_MB);
    /* Switch 2 application memory budget: 9809 MB (12 GB arrangement), unless overridden by memory_mb */
    hos_total_memory = (mb ? mb : 9809ULL) << 20;

    if (os_cpu_mapping_reserve(&sys_map, (size_t)HOS_SYS_BYTES, 0x1000) < 0 ||
        os_cpu_mapping_commit(&sys_map, 0, sys_map.size) < 0)
        hos_fatal(NULL, "mem: cannot allocate system region (%llu MB)", (unsigned long long)(HOS_SYS_BYTES >> 20));
    hos_sys_base = (uint64_t)(uintptr_t)sys_map.data;
    hos_sys_size = (uint64_t)sys_map.size;

    const uint64_t heap_want = hos_total_memory > HOS_HEAP_MIN ? hos_total_memory : HOS_HEAP_MIN;
    if (os_cpu_mapping_reserve(&heap_map, (size_t)heap_want, 0x200000) < 0)
        hos_fatal(NULL, "mem: cannot reserve heap (%llu MB)", (unsigned long long)(heap_want >> 20));
    hos_heap_base = (uint64_t)(uintptr_t)heap_map.data;
    hos_heap_cap = (uint64_t)heap_map.size;

    if (os_cpu_mapping_reserve(&vamm_map, (size_t)HOS_VAMM_BYTES, 0x200000) < 0)
        hos_fatal(NULL, "mem: cannot reserve VAMM region (%llu MB)", (unsigned long long)(HOS_VAMM_BYTES >> 20));
    hos_vamm_base = (uint64_t)(uintptr_t)vamm_map.data;
    hos_vamm_size = (uint64_t)vamm_map.size;
}

int hos_mem_commit(uint64_t addr, uint64_t size) {
    if (!size) return 0;
    const uintptr_t a = (uintptr_t)addr;
    if (in_mapping(&heap_map, a, (size_t)size))
        return os_cpu_mapping_commit(&heap_map, (size_t)(a - (uintptr_t)heap_map.data), (size_t)size);
    if (in_mapping(&vamm_map, a, (size_t)size))
        return os_cpu_mapping_commit(&vamm_map, (size_t)(a - (uintptr_t)vamm_map.data), (size_t)size);
    if (in_mapping(&sys_map, a, (size_t)size))
        return os_cpu_mapping_commit(&sys_map, (size_t)(a - (uintptr_t)sys_map.data), (size_t)size);
    LOCK();
    for (int i = 0; i < nregions; i++) {
        if (in_mapping(&regions[i], a, (size_t)size)) {
            os_cpu_mapping m = regions[i];
            UNLOCK();
            return os_cpu_mapping_commit(&m, (size_t)(a - (uintptr_t)m.data), (size_t)size);
        }
    }
    UNLOCK();
    return 0;
}

void hos_mem_discard(uint64_t addr, uint64_t size) {
    static int keep = -1;
    if (keep < 0) keep = setting_bool(SET_KEEP_FREED_PAGES);
    if (!size || keep) return;
    os_cpu_mapping_discard(GP(addr), (size_t)size);
}

int hos_mapped_range(const void *p, size_t n) {
    if (!p) return 0;
    const uintptr_t a = (uintptr_t)p;
    const uintptr_t img_lo = (uintptr_t)hos_image_mem;
    if (a >= img_lo && a - img_lo <= hos_program_size && n <= hos_program_size - (a - img_lo)) return 1;
    if (in_mapping(&heap_map, a, n) || in_mapping(&vamm_map, a, n) || in_mapping(&sys_map, a, n)) return 1;
    LOCK();
    int found = 0;
    for (int i = 0; i < nregions; i++) {
        if (in_mapping(&regions[i], a, n)) { found = 1; break; }
    }
    UNLOCK();
    return found;
}

int hos_mem_query(uint64_t addr, uint64_t *base, uint64_t *size, uint32_t *state, uint32_t *perm) {
    const uintptr_t img_lo = (uintptr_t)hos_image_mem;
    if (addr >= img_lo && addr < img_lo + hos_program_size) {
        *base = img_lo; *size = hos_program_size; *state = 0x03; *perm = 5;
        return 1;
    }
    if (addr >= hos_heap_base && addr < hos_heap_base + hos_heap_size) {
        *base = hos_heap_base; *size = hos_heap_size; *state = 0x05; *perm = 3;
        return 1;
    }
    if (addr >= hos_sys_base && addr < hos_sys_base + hos_sys_size) {
        *base = hos_sys_base; *size = hos_sys_size; *state = 0x05; *perm = 3;
        return 1;
    }
    if (addr >= hos_vamm_base && addr < hos_vamm_base + hos_vamm_size) {
        *base = hos_vamm_base; *size = hos_vamm_size; *state = 0x05; *perm = 3;
        return 1;
    }
    LOCK();
    for (int i = 0; i < nregions; i++) {
        const uint64_t lo = (uint64_t)(uintptr_t)regions[i].data;
        if (addr >= lo && addr < lo + regions[i].size) {
            *base = lo; *size = regions[i].size; *state = 0x05; *perm = 3;
            UNLOCK();
            return 1;
        }
    }
    UNLOCK();
    return 0;
}

uint64_t hos_mem_resident(void) {
    uint64_t total = 0;
    if (heap_map.data && hos_heap_size) {
        os_cpu_mapping h = heap_map;
        h.size = (size_t)(hos_heap_size < heap_map.size ? hos_heap_size : heap_map.size);
        total += os_cpu_mapping_resident(&h);
    }
    total += os_cpu_mapping_resident(&sys_map);
    LOCK();
    for (int i = 0; i < nregions; i++) total += os_cpu_mapping_resident(&regions[i]);
    UNLOCK();
    return total;
}

uint64_t hos_sys_alloc(uint64_t size, uint64_t align) {
    if (align < 1) align = 1;
    LOCK();
    const uint64_t off = (sys_used + align - 1) & ~(align - 1);
    if (off + size > hos_sys_size) {
        UNLOCK();
        hos_fatal(NULL, "system region exhausted (%#llx bytes asked)", (unsigned long long)size);
    }
    sys_used = off + size;
    UNLOCK();
    const uint64_t a = hos_sys_base + off;
    memset(GP(a), 0, (size_t)size);
    return a;
}

uint64_t hos_region_alloc(uint64_t size, uint64_t align) {
    if (align < 0x1000) align = 0x1000;
    size = (size + 0xFFF) & ~0xFFFULL;
    os_cpu_mapping m;
    if (os_cpu_mapping_reserve(&m, (size_t)size, (size_t)align) < 0 ||
        os_cpu_mapping_commit(&m, 0, m.size) < 0)
        hos_fatal(NULL, "address region allocation failed (%#llx bytes, align %#llx)",
                  (unsigned long long)size, (unsigned long long)align);
    LOCK();
    if (nregions == capregions) {
        capregions = capregions ? capregions * 2 : 64;
        regions = (os_cpu_mapping *)realloc(regions, (size_t)capregions * sizeof *regions);
    }
    regions[nregions++] = m;
    UNLOCK();
    return (uint64_t)(uintptr_t)m.data;
}

void hos_region_free(uint64_t addr) {
    os_cpu_mapping found = {0};
    LOCK();
    for (int i = 0; i < nregions; i++) {
        if ((uint64_t)(uintptr_t)regions[i].data == addr) {
            found = regions[i];
            regions[i] = regions[--nregions];
            break;
        }
    }
    UNLOCK();
    if (found.allocation) os_cpu_mapping_release(&found);
}

int hos_heap_resize(uint64_t size) {
    if (size > hos_heap_cap) return 0;
    if (size < hos_heap_size) {
        memset(GP(hos_heap_base + size), 0, (size_t)(hos_heap_size - size));
        hos_mem_discard(hos_heap_base + size, hos_heap_size - size);
    } else if (size > hos_heap_size) {
        if (os_cpu_mapping_commit(&heap_map, (size_t)hos_heap_size, (size_t)(size - hos_heap_size)) < 0) return 0;
    }
    hos_heap_size = size;
    return 1;
}

/* ---- nn::os memory -------------------------------------------------------------------------------------- */

/* nn::os::SetMemoryHeapSize(unsigned long) -> Result */
HLE(_ZN2nn2os17SetMemoryHeapSizeEm) {
    uint64_t size = ARG(0);
    HOS_TRACE_CALL("SetMemoryHeapSize");
    if (!hos_heap_resize(size)) {
        hos_log("SetMemoryHeapSize(%#llx): exceeds heap capacity %#llx", (unsigned long long)size,
                (unsigned long long)hos_heap_cap);
        RET(0xCA01);   /* svc::ResultOutOfMemory */
        return;
    }
    hos_log("heap: %llu MB at %#llx", (unsigned long long)(size >> 20), (unsigned long long)hos_heap_base);
    RET(0);
}

/* nn::os::AllocateMemoryBlock(unsigned long*, unsigned long) -> Result: 2 MB-aligned blocks from the heap */
HLE(_ZN2nn2os19AllocateMemoryBlockEPmm) {
    uint64_t out = ARG(0), size = (ARG(1) + 0x1FFFFF) & ~0x1FFFFFULL;
    HOS_TRACE_CALL("AllocateMemoryBlock");
    LOCK();
    uint64_t a = hos_heap_base + hos_heap_used;
    int ok = hos_heap_used + size <= hos_heap_size;
    if (ok) hos_heap_used += size;
    UNLOCK();
    if (!ok) {
        hos_log("AllocateMemoryBlock(%#llx): heap exhausted", (unsigned long long)size);
        RET(0x1A01);   /* os::ResultOutOfMemory */
        return;
    }
    G64(out) = a;
    RET(0);
}

/* nn::os::AllocateAddressRegion(unsigned long*, unsigned long) -> Result */
HLE(_ZN2nn2os21AllocateAddressRegionEPmm) {
    HOS_TRACE_CALL("AllocateAddressRegion");
    G64(ARG(0)) = hos_region_alloc(ARG(1), 0x10000);
    RET(0);
}

/* nn::os::FreeAddressRegion(unsigned long) -> Result */
HLE(_ZN2nn2os17FreeAddressRegionEm) {
    HOS_TRACE_CALL("FreeAddressRegion");
    hos_region_free(ARG(0));
    RET(0);
}

/* nn::os::AllocateMemoryPages(unsigned long, unsigned long) -> Result: fresh pages read as zero, live pages untouched */
HLE(_ZN2nn2os19AllocateMemoryPagesEmm) {
    HOS_TRACE_CALL("AllocateMemoryPages");
    const uint64_t a = ARG(0), n = ARG(1);
    static int zero_all = -1;
    if (zero_all < 0) zero_all = setting_bool(SET_ZERO_ALL_PAGES);
    hos_commit(a, n);
    if (zero_all && n) memset(GP(a), 0, (size_t)n);
    RET(0);
}

/* nn::os::FreeMemoryPages(unsigned long, unsigned long) -> Result */
HLE(_ZN2nn2os15FreeMemoryPagesEmm) {
    HOS_TRACE_CALL("FreeMemoryPages");
    const uint64_t lo = (ARG(0) + 0xFFF) & ~0xFFFULL, hi = (ARG(0) + ARG(1)) & ~0xFFFULL;
    if (hi > lo) os_cpu_mapping_discard(GP(lo), (size_t)(hi - lo));
    RET(0);
}

/* nn::os::QueryMemoryInfo(nn::os::MemoryInfo*). */
HLE(_ZN2nn2os15QueryMemoryInfoEPNS0_10MemoryInfoE) {
    uint64_t info = ARG(0);
    HOS_TRACE_CALL("QueryMemoryInfo");
    G64(info + 0x00) = hos_total_memory;                       /* total available */
    G64(info + 0x08) = hos_program_size + (16ULL << 20);       /* total used: program + system */
    G64(info + 0x10) = hos_heap_size;                          /* total heap */
    G64(info + 0x18) = hos_heap_used;                          /* allocated heap */
    G64(info + 0x20) = hos_program_size;                       /* program */
    G64(info + 0x28) = 0;                                      /* thread stacks */
    G32(info + 0x30) = 1;                                      /* threads */
}

/* nn::os::SetDyingMessageRegion(unsigned long, unsigned long) -> Result */
HLE(_ZN2nn2os21SetDyingMessageRegionEmm) { RET(0); }

/* The ledger's owners in MB into out, their sum in bytes, and the address space handed to the guest. */
size_t hos_mem_ledger(char *out, size_t cap, uint64_t *ours, uint64_t *guest_committed) {
    static const char *const names[HL_N] = {"nvn recordings", "nvn command memory", "terrain tiles kept", "video pictures"};
    size_t k = 0;
    uint64_t sum = 0;
    for (int i = 0; i < HL_N; i++) {
        const int64_t b = __atomic_load_n(&hos_ledger[i], __ATOMIC_RELAXED);
        sum += (uint64_t)b;
        const int n = snprintf(out + k, k < cap ? cap - k : 0, "%s%s %lld", i ? ", " : "", names[i], (long long)(b / (1 << 20)));
        if (n > 0) k += (size_t)n;
    }
    LOCK();
    uint64_t g = hos_program_size + hos_sys_size + hos_heap_size;
    for (int i = 0; i < nregions; i++) g += regions[i].size;
    UNLOCK();
    *ours = sum, *guest_committed = g;
    return k < cap ? k : (cap ? cap - 1 : 0);
}
