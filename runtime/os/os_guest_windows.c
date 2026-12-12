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
    /* Every mapping is reserved with MEM_WRITE_WATCH (os_mem_watch needs it: the renderer watches pools anywhere in
       these mappings and treats a failed watch as fatal). No fallback to a reservation without it: one would only
       fail later, at the watch, far from the cause; a reservation that cannot have it fails here instead. */
    void *allocation = VirtualAlloc(NULL, alloc_size, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE);
    if (!allocation)
        return GetLastError() == ERROR_NOT_ENOUGH_MEMORY || GetLastError() == ERROR_COMMITMENT_LIMIT ? OS_ENOMEM : OS_EFAIL;
    void *p = (void *)(((uintptr_t)allocation + alignment - 1) & ~(uintptr_t)(alignment - 1));
    mapping->data = p;
    mapping->size = rounded;
    mapping->allocation = allocation;
    mapping->allocation_size = alloc_size;
    return OS_OK;
}

int os_cpu_mapping_reserve_at(os_cpu_mapping *mapping, uint64_t addr, size_t size) {
    if (!mapping || !size || (addr & 0xffff)) return OS_EINVAL;
    const size_t rounded = (size + 4095) & ~(size_t)4095;
    void *p = VirtualAlloc((void *)(uintptr_t)addr, rounded, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE);
    if (!p) return OS_EFAIL;
    mapping->data = mapping->allocation = p;
    mapping->size = mapping->allocation_size = rounded;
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

int os_cpu_mapping_protect(void *p, size_t n, int access) {
    DWORD was;
    const DWORD prot = access == OS_CPU_NO_ACCESS ? PAGE_NOACCESS : access == OS_CPU_READ ? PAGE_READONLY : PAGE_READWRITE;
    return VirtualProtect(p, n, prot, &was) ? OS_OK : OS_EFAIL;
}

void os_cpu_mapping_release(os_cpu_mapping *mapping) {
    if (mapping && mapping->allocation) VirtualFree(mapping->allocation, 0, MEM_RELEASE);
    if (mapping) memset(mapping, 0, sizeof *mapping);
}

/* ---- the dirty-page watch: MEM_WRITE_WATCH ----
   GetWriteWatch and ResetWriteWatch take a range inside one allocation (one VirtualAlloc reservation) and fail
   otherwise. A scan's [base, base + size) may span several watched ranges, the unwatched gaps between them and several
   reservations, so the watched ranges are kept here, split at reservation boundaries when watched (pieces, sorted, never
   overlapping), and a scan asks the system about the pieces it overlaps only. */
typedef struct { uintptr_t lo, hi; } ww_piece;
static ww_piece *ww;
static size_t ww_n, ww_cap;
static os_mutex ww_lock = OS_MUTEX_INIT;

static size_t ww_first(uintptr_t a) {   /* the first piece ending above a */
    size_t lo = 0, hi = ww_n;
    while (lo < hi) {
        const size_t m = lo + (hi - lo) / 2;
        if (ww[m].hi > a) hi = m;
        else lo = m + 1;
    }
    return lo;
}

/* The pieces of [base, base + size): each inside one reservation, write-watched, its pages reset (clean). Fails
   (OS_EFAIL) when part of it is not reserved or its reservation was made without MEM_WRITE_WATCH. */
int os_mem_watch_test_fallback(size_t budget) {
    (void)budget;
    return OS_EINVAL;   /* (MEM_WRITE_WATCH is the only watch) */
}

int os_mem_watch(void *base, size_t size) {
    if (!base || !size || ((uintptr_t)base & 4095u) || (size & 4095u)) return OS_EINVAL;
    const uintptr_t lo = (uintptr_t)base, hi = lo + size;
    if (hi < lo) return OS_EINVAL;
    os_mutex_lock(&ww_lock);
    const size_t at = ww_first(lo);
    if (at < ww_n && ww[at].lo < hi) {   /* (overlaps a watched range) */
        os_mutex_unlock(&ww_lock);
        return OS_EINVAL;
    }
    int rc = OS_OK;
    size_t added = 0;
    for (uintptr_t p = lo; p < hi;) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery((void *)p, &mi, sizeof mi) || mi.State == MEM_FREE) { rc = OS_EINVAL; break; }
        const void *alloc = mi.AllocationBase;
        uintptr_t q = (uintptr_t)mi.BaseAddress + mi.RegionSize;
        while (q < hi && VirtualQuery((void *)q, &mi, sizeof mi) && mi.State != MEM_FREE && mi.AllocationBase == alloc)
            q = (uintptr_t)mi.BaseAddress + mi.RegionSize;
        if (q > hi) q = hi;
        if (ResetWriteWatch((void *)p, q - p) != 0) { rc = OS_EFAIL; break; }   /* (no MEM_WRITE_WATCH) */
        if (ww_n + added == ww_cap) {
            const size_t cap = ww_cap ? ww_cap * 2 : 256;
            ww_piece *g = (ww_piece *)realloc(ww, cap * sizeof *g);
            if (!g) { rc = OS_ENOMEM; break; }
            ww = g, ww_cap = cap;
        }
        ww[ww_n + added].lo = p, ww[ww_n + added].hi = q;   /* (staged past the end; moved into place below) */
        added++;
        p = q;
    }
    if (rc == OS_OK && added) {
        ww_piece staged[64];
        ww_piece *tmp = added <= 64 ? staged : (ww_piece *)malloc(added * sizeof *tmp);
        if (!tmp) {
            rc = OS_ENOMEM;
        } else {
            memcpy(tmp, ww + ww_n, added * sizeof *tmp);
            memmove(ww + at + added, ww + at, (ww_n - at) * sizeof *ww);
            memcpy(ww + at, tmp, added * sizeof *tmp);
            ww_n += added;
            if (tmp != staged) free(tmp);
        }
    }
    os_mutex_unlock(&ww_lock);
    return rc;
}

/* The pieces inside [base, base + size) dropped (the reservation keeps watching writes; nothing asks any more) */
int os_mem_unwatch(void *base, size_t size) {
    if (!base || !size || ((uintptr_t)base & 4095u) || (size & 4095u)) return OS_EINVAL;
    const uintptr_t lo = (uintptr_t)base, hi = lo + size;
    os_mutex_lock(&ww_lock);
    const size_t a = ww_first(lo);
    size_t b = a;
    while (b < ww_n && ww[b].lo >= lo && ww[b].hi <= hi) b++;
    if (b > a) {
        memmove(ww + a, ww + b, (ww_n - b) * sizeof *ww);
        ww_n -= b - a;
    }
    os_mutex_unlock(&ww_lock);
    return b > a ? OS_OK : OS_EINVAL;
}

/* The written pages of the watched pieces inside [base, base + size), as runs relative to base, each reported page
   reset. First every piece is read (without resetting) in windows of at most kPages pages, so one GetWriteWatch call
   returns all of a window's written pages, until runs is full; then the reported pages alone are reset, a run (split
   at pieces) at a time. A write between the read and the reset is not lost: the caller copies the pages after this
   returns. A page not reported (runs full) keeps its mark for the next scan. < 0 only when a read was refused, and
   then nothing has been reset (the next scan sees it all again); a refused reset only reports those pages again. */
long os_mem_written(void *base, size_t size, uint64_t (*runs)[2], size_t max) {
    if (!base || !size || !runs || !max || ((uintptr_t)base & 4095u) || (size & 4095u)) return OS_EINVAL;
    enum { kPages = 256 };
    void *pages[kPages];
    const uintptr_t lo = (uintptr_t)base, hi = lo + size;
    size_t n = 0;
    int full = 0;
    os_mutex_lock(&ww_lock);
    const size_t first = ww_first(lo);
    for (size_t i = first; !full && i < ww_n && ww[i].lo < hi; i++) {
        const uintptr_t a = ww[i].lo > lo ? ww[i].lo : lo, b = ww[i].hi < hi ? ww[i].hi : hi;
        for (uintptr_t at = a; !full && at < b;) {
            const size_t window = b - at < (size_t)kPages * 4096u ? (size_t)(b - at) : (size_t)kPages * 4096u;
            ULONG_PTR count = kPages;
            DWORD gran = 0;
            if (GetWriteWatch(0, (void *)at, window, pages, &count, &gran) != 0 || !gran) {
                os_mutex_unlock(&ww_lock);
                return OS_EFAIL;
            }
            for (ULONG_PTR k = 0; k < count; k++) {
                const uint64_t off = (uint64_t)((uintptr_t)pages[k] - lo), end = off + gran;
                if (n && runs[n - 1][1] == off) runs[n - 1][1] = end;
                else if (n < max) runs[n][0] = off, runs[n][1] = end, n++;
                else { full = 1; break; }
            }
            at += window;
        }
    }
    size_t i = first;
    for (size_t k = 0; k < n; k++) {   /* (runs and pieces both ascend) */
        const uintptr_t a = lo + (uintptr_t)runs[k][0], b = lo + (uintptr_t)runs[k][1];
        while (i < ww_n && ww[i].hi <= a) i++;
        for (size_t j = i; j < ww_n && ww[j].lo < b; j++) {
            const uintptr_t c = ww[j].lo > a ? ww[j].lo : a, d = ww[j].hi < b ? ww[j].hi : b;
            (void)ResetWriteWatch((void *)c, (SIZE_T)(d - c));
        }
    }
    os_mutex_unlock(&ww_lock);
    return (long)n;
}
#endif
