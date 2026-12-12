/* Native host memory manager: independent OS mappings for the system region, heap, VAMM region, and address regions.
   Every address returned to guest code is a real native host pointer (no fixed guest window, no translation layer). */
#include "hos.h"
#include "hos_ledger.h"
#include "os_guest.h"
#include "host.h"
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

/* mem.fixed: the guest's memory at the same addresses each run, so that what the game keeps of them (its pointers, a
   heap's order) is the same, with the process's own (the executable, the libraries, the threads' memory) not
   randomized (hos_main.c). Far below the executable and the libraries' mappings (0x5555... and 0x7fff... without
   randomization). An address region comes from a window of its own for each asking thread and size: the window that
   the thread's name, how many threads took that name before it, and the size hash to (a taken one: the next), bumped
   up by that thread's asks of that size alone, freed regions not reused. So a region's address follows only its own
   thread's asks of its size, not how the threads' asks interleave nor the other sizes' (kokiri: some 7,400 regions a
   run in 535 such windows, 5,560 of them the "Resource Memory" thread's for the loads, of the same sizes in another
   order each run; the largest 306 MiB) */
enum { FIXED_SYS_AT = 0x010000000000ULL, FIXED_HEAP_AT = 0x020000000000ULL, FIXED_VAMM_AT = 0x030000000000ULL,
       FIXED_REGIONS_AT = 0x040000000000ULL, WINDOW_BITS = 29, WINDOWS = 1 << 17,   /* (512 MiB each, to 0x440000000000) */
       KEYS = 4096, NAMES = 256 };
static int fixed;
/* (under the lock) the windows taken, each by its key; the threads' names, each owner's index among those of its name */
static uint32_t *window_used;   /* (a bit a window) */
static struct { const void *owner; uint64_t name, size; uint32_t window; uint64_t next; } keys[KEYS];
static int nkeys;
static struct { const void *owner; uint64_t name; int index; } names[NAMES];
static int nnames;
static uint64_t name_hash(const char *s) {
    uint64_t h = 1469598103934665603ULL;   /* (FNV-1a) */
    while (*s) h = (h ^ (uint8_t)*s++) * 1099511628211ULL;
    return h;
}
static int name_index(const void *owner, uint64_t name) {
    int index = 0;
    for (int i = 0; i < nnames; i++) {
        if (names[i].name != name) continue;
        if (names[i].owner == owner) return names[i].index;
        index++;
    }
    if (nnames < NAMES) names[nnames].owner = owner, names[nnames].name = name, names[nnames++].index = index;
    return index;
}
static uint32_t window_claim(uint64_t h, const char *nm, uint64_t size) {
    if (!window_used) window_used = (uint32_t *)calloc(WINDOWS / 32, sizeof *window_used);
    const uint32_t first = (uint32_t)(h >> 40) % WINDOWS;
    uint32_t w = first;
    int probes = 0;
    while (window_used[w / 32] & 1u << (w % 32)) {
        if (++probes == WINDOWS) hos_fatal(NULL, "mem: the fixed address regions' %d windows are taken", WINDOWS);
        w = (w + 1) % WINDOWS;
    }
    window_used[w / 32] |= 1u << (w % 32);
    if (probes) hos_log("mem: thread %s, size %#llx: its address window %u was taken, %d on", nm, (unsigned long long)size, first, probes);
    return w;
}
static int reserve(os_cpu_mapping *m, uint64_t at, size_t size, size_t align) {
    if (!fixed) return os_cpu_mapping_reserve(m, size, align);
    const int r = os_cpu_mapping_reserve_at(m, at, size);
    if (r < 0) hos_fatal(NULL, "mem: the fixed address %#llx (%#zx bytes) is taken (mem.fixed=0 lets the system choose)",
                         (unsigned long long)at, size);
    return r;
}

/* the next fixed address for the asking thread and size (under the lock) */
static uint64_t window_take(uint64_t size, uint64_t align) {
    HosThread *self = hos_self();
    const char *nm = self ? hos_thread_name(self) : "(host)";
    const uint64_t name = name_hash(nm);
    int k = 0;
    while (k < nkeys && !(keys[k].owner == (const void *)self && keys[k].name == name && keys[k].size == size)) k++;
    if (k == nkeys) {
        if (nkeys == KEYS) hos_fatal(NULL, "mem: more than %d fixed address windows asked for", KEYS);
        const uint64_t h = (name ^ (uint64_t)name_index(self, name) * 0x9e3779b97f4a7c15ULL ^ size * 0xc2b2ae3d27d4eb4fULL) * 0xff51afd7ed558ccdULL;
        keys[k].owner = self, keys[k].name = name, keys[k].size = size, keys[k].window = window_claim(h, nm, size);
        keys[k].next = FIXED_REGIONS_AT + ((uint64_t)keys[k].window << WINDOW_BITS);
        nkeys++;
    }
    uint64_t at = (keys[k].next + align - 1) & ~(align - 1);
    if (at + size > FIXED_REGIONS_AT + ((uint64_t)(keys[k].window + 1) << WINDOW_BITS)) {
        /* (a full window, or a region larger than one: the next windows free in a row, for this key from now on) */
        const uint64_t n = (size + align + (1ULL << WINDOW_BITS) - 1) >> WINDOW_BITS;
        uint32_t w = (keys[k].window + 1) % WINDOWS;
        for (;;) {
            uint64_t i = 0;
            while (i < n && w + i < WINDOWS && !(window_used[(w + i) / 32] & 1u << ((w + i) % 32))) i++;
            if (i == n) break;
            w = (uint32_t)((w + i + 1) % WINDOWS);
        }
        for (uint64_t i = 0; i < n; i++) window_used[(w + i) / 32] |= 1u << ((w + i) % 32);
        keys[k].window = (uint32_t)(w + n - 1);
        at = (FIXED_REGIONS_AT + ((uint64_t)w << WINDOW_BITS) + align - 1) & ~(align - 1);
    }
    keys[k].next = at + size;
    return at;
}

static os_cpu_mapping *regions;
static uint8_t **region_bits;   /* (per region: a bit a page AllocateMemoryPages mapped, made at its first map) */
static int nregions, capregions;
static uint8_t *vamm_bits;
/* Bytes mapped by AllocateMemoryPages / MapPhysicalMemory in the address regions and the VAMM region, as the kernel counts
   them: a page mapped twice counts once, an unmap counts only pages that were mapped. Under the lock. */
static uint64_t pages_mapped;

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

    fixed = setting_bool(SET_FIXED_ADDRESSES);
    if (reserve(&sys_map, FIXED_SYS_AT, (size_t)HOS_SYS_BYTES, 0x1000) < 0 ||
        os_cpu_mapping_commit(&sys_map, 0, sys_map.size) < 0)
        hos_fatal(NULL, "mem: cannot allocate system region (%llu MB)", (unsigned long long)(HOS_SYS_BYTES >> 20));
    hos_sys_base = (uint64_t)(uintptr_t)sys_map.data;
    hos_sys_size = (uint64_t)sys_map.size;

    const uint64_t heap_want = hos_total_memory > HOS_HEAP_MIN ? hos_total_memory : HOS_HEAP_MIN;
    if (reserve(&heap_map, FIXED_HEAP_AT, (size_t)heap_want, 0x200000) < 0)
        hos_fatal(NULL, "mem: cannot reserve heap (%llu MB)", (unsigned long long)(heap_want >> 20));
    hos_heap_base = (uint64_t)(uintptr_t)heap_map.data;
    hos_heap_cap = (uint64_t)heap_map.size;

    if (reserve(&vamm_map, FIXED_VAMM_AT, (size_t)HOS_VAMM_BYTES, 0x200000) < 0)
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

void hos_memory_regions(uint64_t out[8]) {
    const os_cpu_mapping *maps[] = {&heap_map, &vamm_map, &sys_map};
    out[0] = (uint64_t)(uintptr_t)hos_image_mem, out[1] = hos_program_size;
    for (int i = 0; i < 3; i++) out[2 + 2 * i] = (uint64_t)(uintptr_t)maps[i]->data, out[3 + 2 * i] = (uint64_t)maps[i]->size;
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

/* (the guest's memory as ranges {base, size, kind}: kind 0 the relocated image, 1 the heap (its set size), 2 the system
   region, 3 the VAMM reservation (whole: committed parts are what is resident), 4.. the address regions; up to cap
   into out, returns how many there are. For a state snapshot (games/oot/patches/state_snap.c)) */
int hos_mem_ranges(uint64_t (*out)[3], int cap) {
    int n = 0;
#define HOS_MR(b, s, k) do { if (n < cap) out[n][0] = (b), out[n][1] = (s), out[n][2] = (k); n++; } while (0)
    HOS_MR((uint64_t)(uintptr_t)hos_image_mem, hos_program_size, 0);
    HOS_MR(hos_heap_base, hos_heap_size, 1);
    HOS_MR(hos_sys_base, hos_sys_size, 2);
    HOS_MR(hos_vamm_base, hos_vamm_size, 3);
    LOCK();
    for (int i = 0; i < nregions; i++)
        if (regions[i].data && regions[i].size) HOS_MR((uint64_t)(uintptr_t)regions[i].data, (uint64_t)regions[i].size, 4);
    UNLOCK();
#undef HOS_MR
    return n;
}
uint64_t hos_mem_resident(void) {
    uint64_t total = 0;
    if (heap_map.data && hos_heap_size) {
        os_cpu_mapping h = heap_map;
        h.size = (size_t)(hos_heap_size < heap_map.size ? hos_heap_size : heap_map.size);
        total += os_cpu_mapping_resident(&h);
    }
    total += os_cpu_mapping_resident(&sys_map);
    total += os_cpu_mapping_resident(&vamm_map);
    LOCK();
    for (int i = 0; i < nregions; i++) total += os_cpu_mapping_resident(&regions[i]);
    UNLOCK();
    return total;
}

/* [a, a + n) mapped (set) or unmapped by AllocateMemoryPages / FreeMemoryPages or svc MapPhysicalMemory / UnmapPhysicalMemory,
   in the address region or the VAMM region that holds it: pages_mapped follows, a page counted once however often it is
   mapped. (The heap is counted whole, by its size, so a map there is not counted again.) A map takes every page it
   touches, an unmap only the pages it covers whole, as the discard does. */
void hos_pages_mapped(uint64_t a, uint64_t n, int set) {
    const uint64_t lo = set ? a & ~0xFFFULL : (a + 0xFFF) & ~0xFFFULL;
    const uint64_t hi = set ? (a + n + 0xFFF) & ~0xFFFULL : (a + n) & ~0xFFFULL;
    if (!n || hi <= lo) return;
    LOCK();
    uint8_t **bits = NULL;
    uintptr_t base = 0;
    size_t size = 0;
    if (in_mapping(&vamm_map, (uintptr_t)lo, (size_t)(hi - lo))) {
        bits = &vamm_bits, base = (uintptr_t)vamm_map.data, size = vamm_map.size;
    } else {
        for (int i = 0; i < nregions; i++)
            if (in_mapping(&regions[i], (uintptr_t)lo, (size_t)(hi - lo))) {
                bits = &region_bits[i], base = (uintptr_t)regions[i].data, size = regions[i].size;
                break;
            }
    }
    if (bits && !*bits && set && !(*bits = (uint8_t *)calloc(((size >> 12) + 7) >> 3, 1))) {
        UNLOCK();
        hos_fatal(NULL, "mem: no memory for the page map of a %llu MB region", (unsigned long long)(size >> 20));
    }
    if (bits && *bits) {
        uint8_t *b = *bits;
        for (uint64_t p = (lo - base) >> 12, e = (hi - base) >> 12; p < e; p++) {
            const uint8_t m = (uint8_t)(1u << (p & 7));
            if (set && !(b[p >> 3] & m)) b[p >> 3] |= m, pages_mapped += 0x1000;
            else if (!set && (b[p >> 3] & m)) b[p >> 3] &= (uint8_t)~m, pages_mapped -= 0x1000;
        }
    }
    UNLOCK();
}

/* The memory the game uses, as the console's kernel counts it: the program, the system's part (main thread stack, TLS,
   the SDK's own: 16 MB), the heap whole (SetMemoryHeapSize maps it all) and the pages mapped outside it. With mem.real_used
   off, the old answers: program + 16 MB (QueryMemoryInfo) and program + heap (svc GetInfo), which left every mapped page
   out, and the game's virtual-address heap saw the console's free memory several GB larger than it is. */
#define HOS_SYSTEM_USED (16ULL << 20)
uint64_t hos_mem_used_told(int svc) {
    static int real = -1;
    if (real < 0) real = setting_bool(SET_MEM_REAL_USED);
    if (!real) return svc ? hos_program_size + hos_heap_size : hos_program_size + HOS_SYSTEM_USED;
    LOCK();
    const uint64_t pages = pages_mapped;
    UNLOCK();
    return hos_program_size + HOS_SYSTEM_USED + hos_heap_size + pages;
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
    uint64_t at = 0;
    if (fixed) {
        LOCK();
        at = window_take(size, align);
        UNLOCK();    }
    if (reserve(&m, at, (size_t)size, (size_t)align) < 0 ||
        os_cpu_mapping_commit(&m, 0, m.size) < 0)
        hos_fatal(NULL, "address region allocation failed (%#llx bytes, align %#llx)",
                  (unsigned long long)size, (unsigned long long)align);
    LOCK();
    if (nregions == capregions) {
        capregions = capregions ? capregions * 2 : 64;
        regions = (os_cpu_mapping *)realloc(regions, (size_t)capregions * sizeof *regions);
        region_bits = (uint8_t **)realloc(region_bits, (size_t)capregions * sizeof *region_bits);
    }
    region_bits[nregions] = NULL;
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
            if (region_bits[i]) {   /* (its mapped pages go with it) */
                const size_t nb = (found.size >> 12) + 7 >> 3;
                for (size_t b = 0; b < nb; b++) pages_mapped -= (uint64_t)__builtin_popcount(region_bits[i][b]) << 12;
                free(region_bits[i]);
            }
            regions[i] = regions[--nregions];
            region_bits[i] = region_bits[nregions];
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
    hos_pages_mapped(a, n, 1);
    if (zero_all && n) memset(GP(a), 0, (size_t)n);
    RET(0);
}

/* nn::os::FreeMemoryPages(unsigned long, unsigned long) -> Result */
HLE(_ZN2nn2os15FreeMemoryPagesEmm) {
    HOS_TRACE_CALL("FreeMemoryPages");
    const uint64_t lo = (ARG(0) + 0xFFF) & ~0xFFFULL, hi = (ARG(0) + ARG(1)) & ~0xFFFULL;
    if (hi > lo) os_cpu_mapping_discard(GP(lo), (size_t)(hi - lo));
    hos_pages_mapped(ARG(0), ARG(1), 0);
    RET(0);
}

/* nn::os::QueryMemoryInfo(nn::os::MemoryInfo*). */
HLE(_ZN2nn2os15QueryMemoryInfoEPNS0_10MemoryInfoE) {
    uint64_t info = ARG(0);
    HOS_TRACE_CALL("QueryMemoryInfo");
    G64(info + 0x00) = hos_total_memory;                       /* total available */
    G64(info + 0x08) = hos_mem_used_told(0);                   /* total used: program, system, heap, mapped pages */
    G64(info + 0x10) = hos_heap_size;                          /* total heap */
    G64(info + 0x18) = hos_heap_used;                          /* allocated heap */
    G64(info + 0x20) = hos_program_size;                       /* program */
    G64(info + 0x28) = 0;                                      /* thread stacks */
    G32(info + 0x30) = 1;                                      /* threads */
}

/* nn::os::SetDyingMessageRegion(unsigned long, unsigned long) -> Result */
HLE(_ZN2nn2os21SetDyingMessageRegionEmm) { RET(0); }

/* The ledger's owners in MB into out, and the figures of the guest's memory (renderer/api/host.h). */
size_t hos_mem_ledger(char *out, size_t cap, hos_mem_figures *f) {
    static const char *const names[HL_N] = {"nvn recordings", "nvn command memory", "terrain tiles kept", "video pictures"};
    size_t k = 0;
    uint64_t sum = 0;
    for (int i = 0; i < HL_N; i++) {
        const int64_t b = __atomic_load_n(&hos_ledger[i], __ATOMIC_RELAXED);
        sum += (uint64_t)b;
        const int n = snprintf(out + k, k < cap ? cap - k : 0, "%s%s %lld", i ? ", " : "", names[i], (long long)(b / (1 << 20)));
        if (n > 0) k += (size_t)n;
    }
    memset(f, 0, sizeof *f);
    f->ours = sum;
    f->used_told = hos_mem_used_told(0);
    f->total_told = hos_total_memory;
    const os_cpu_mapping img = {.data = hos_image_mem, .size = (size_t)(hos_program_size & ~0xFFFULL)};
    f->res_program = os_cpu_mapping_resident(&img);
    f->res_system = os_cpu_mapping_resident(&sys_map);
    f->res_vamm = os_cpu_mapping_resident(&vamm_map);
    if (heap_map.data && hos_heap_size) {
        os_cpu_mapping h = heap_map;
        h.size = (size_t)(hos_heap_size < heap_map.size ? hos_heap_size : heap_map.size);
        f->res_heap = os_cpu_mapping_resident(&h);
    }
    LOCK();
    uint64_t g = hos_program_size + hos_sys_size + hos_heap_size;
    for (int i = 0; i < nregions; i++) g += regions[i].size;
    f->pages = pages_mapped;
    os_cpu_mapping *copy = (os_cpu_mapping *)malloc((size_t)(nregions ? nregions : 1) * sizeof *copy);
    const int nr = copy ? nregions : 0;
    if (copy) memcpy(copy, regions, (size_t)nr * sizeof *copy);
    UNLOCK();
    /* (mincore outside the lock: the regions are 13 GB of address space in play; one freed meanwhile only answers 0) */
    for (int i = 0; i < nr; i++) f->res_regions += os_cpu_mapping_resident(&copy[i]);
    free(copy);
    f->handed_out = g;
    return k < cap ? k : (cap ? cap - 1 : 0);
}
