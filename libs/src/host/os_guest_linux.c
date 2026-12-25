/* Linux implementation of host-native CPU mappings (os_guest.h). No fixed address is requested and each mapping is
   independent; MAP_NORESERVE demand-pages on first touch and MADV_DONTNEED returns pages to zeroed state. */
#define _GNU_SOURCE
#if defined(__linux__)
#include "os_guest.h"
#include "os.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <linux/userfaultfd.h>
/* (the game build's sysroot has Linux 5.15 uapi headers: userfaultfd's async write-protect and PAGEMAP_SCAN, Linux 6.7's,
   as the kernel defines them; the running kernel's answer decides whether they are used) */
#ifndef UFFD_FEATURE_WP_UNPOPULATED
#define UFFD_FEATURE_WP_UNPOPULATED (1 << 13)
#endif
#ifndef UFFD_FEATURE_WP_ASYNC
#define UFFD_FEATURE_WP_ASYNC (1 << 15)
#endif
#ifndef PAGEMAP_SCAN
#include <linux/ioctl.h>
#include <linux/types.h>
#define PAGE_IS_WPALLOWED (1 << 0)
#define PAGE_IS_WRITTEN (1 << 1)
struct page_region { __u64 start, end, categories; };
#define PM_SCAN_WP_MATCHING (1 << 0)
#define PM_SCAN_CHECK_WPASYNC (1 << 1)
struct pm_scan_arg {
    __u64 size, flags, start, end, walk_end, vec, vec_len, max_pages, category_inverted, category_mask, category_anyof_mask,
        return_mask;
};
#define PAGEMAP_SCAN _IOWR('f', 16, struct pm_scan_arg)
#endif
#include <signal.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

static void mp_kernel_write(void *p, size_t n);
static int watch_mode = 0; /* 0 = uninit, 1 = userfaultfd+PAGEMAP_SCAN, 2 = mprotect+SIGSEGV */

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

int os_cpu_mapping_reserve_at(os_cpu_mapping *mapping, uint64_t addr, size_t size) {
    if (!mapping || !size || (addr & 4095) || size > SIZE_MAX - 4095) return OS_EINVAL;
    const size_t rounded = (size + 4095) & ~(size_t)4095;
    void *p = mmap((void *)(uintptr_t)addr, rounded, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) return errno == ENOMEM ? OS_ENOMEM : OS_EFAIL;
    if (p != (void *)(uintptr_t)addr) {   /* (a kernel before 4.17 takes the flag as a hint) */
        munmap(p, rounded);
        return OS_EFAIL;
    }
    madvise(p, rounded, MADV_NOHUGEPAGE);
    madvise(p, rounded, MADV_DONTDUMP);
    mapping->data = mapping->allocation = p;
    mapping->size = mapping->allocation_size = rounded;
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
    if (hi <= lo) return;
    madvise((void *)lo, (size_t)(hi - lo), MADV_DONTNEED);
    /* (the mprotect watch sees no write in the zeroing: watched pages in it are marked written, after it, so a scan
       between the two cannot report the old contents as the last) */
    if (__atomic_load_n(&watch_mode, __ATOMIC_ACQUIRE) == 2) mp_kernel_write((void *)lo, (size_t)(hi - lo));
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

int os_cpu_mapping_protect(void *p, size_t n, int access) {
    const int prot = access == OS_CPU_NO_ACCESS ? PROT_NONE : access == OS_CPU_READ ? PROT_READ : PROT_READ | PROT_WRITE;
    return mprotect(p, n, prot) == 0 ? OS_OK : OS_EFAIL;
}

void os_cpu_mapping_release(os_cpu_mapping *mapping) {
    if (mapping && mapping->allocation) munmap(mapping->allocation, mapping->allocation_size);
    if (mapping) memset(mapping, 0, sizeof *mapping);
}

/* Asynchronous kernel write-protection via userfaultfd (UFFD_FEATURE_WP_ASYNC: writes clear WP in the kernel without
   delivering faults to user space) paired with PAGEMAP_SCAN (PM_SCAN_WP_MATCHING + PAGE_IS_WRITTEN) to query and
   re-arm dirty pages atomically in a single syscall. Unprivileged (UFFD_USER_MODE_ONLY).
   Falls back to mprotect(PROT_READ) + a fault handler when userfaultfd is blocked (e.g. seccomp sandbox or older
   kernels). */
static os_mutex uffd_lock = OS_MUTEX_INIT;
static int uffd_fd = -1;
static int pagemap_fd = -1;

/* ---- the mprotect fallback ----
   Each watched range keeps a bit per 4 KiB page. The invariant, kept under the range's spin lock: a page the watch has
   made writable has its bit set. So any write that succeeds (the program's after its fault, or the kernel's into a
   buffer the hook opened) is reported by a later scan: a scan re-protects a page before it clears the bit, and the
   caller copies the page after the scan. (A set bit on a still read-only page is harmless: reported once more.)
   The ranges: a table sorted by address, never changed once published, replaced whole by watch and unwatch (under
   uffd_lock). The fault handler (os_linux.c's, through os_fault_set_watch: asked before every other handler, on the
   alternate signal stack) and the kernel-write hook find a range by binary search without a lock, inside an epoch: a
   reader counts itself on the epoch's parity; a writer that replaced the table flips the epoch and waits for the old
   parity's readers to drain before freeing the old table or a removed range.
   VMAs: a writable page between read-only ones is a VMA of its own (vm.max_map_count). While fewer pages than a
   quarter of the limit are writable, a fault opens its page alone (reports stay exact); beyond that, the aligned block
   of 64 pages around it (one bitmap word), all marked written (more reported than written, never less). A scan
   re-protects whole runs, so neighbouring VMAs merge back. If an mprotect still fails (ENOMEM), the whole range is
   opened and marked. */
typedef struct mp_range {
    uintptr_t lo, hi;
    int lock;
    uint64_t dirty[];   /* bit per page */
} mp_range;
typedef struct { size_t n; mp_range *r[]; } mp_table;
static mp_table *mp_tab;                       /* (sorted by lo; ranges never overlap) */
static unsigned mp_epoch, mp_readers[2];
static size_t mp_writable;                     /* bits set, over all ranges: pages the watch made writable */
static size_t mp_budget = 16384;               /* writable pages before faults open whole blocks */
static int mp_forced;                          /* (os_mem_watch_test_fallback) */
static size_t mp_forced_budget;
static int mp_unwatched;                       /* (any unwatch done: a fault may have raced it) */
static __thread uintptr_t mp_retry;            /* (the page whose unclaimed write fault was resumed once) */

static inline void mp_lock(mp_range *r) {   /* (async-signal-safe: no syscall but sched_yield) */
    while (__atomic_exchange_n(&r->lock, 1, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(&r->lock, __ATOMIC_RELAXED)) sched_yield();
}
static inline void mp_unlock(mp_range *r) { __atomic_store_n(&r->lock, 0, __ATOMIC_RELEASE); }

static unsigned mp_enter(void) {
    for (;;) {
        const unsigned e = __atomic_load_n(&mp_epoch, __ATOMIC_SEQ_CST);
        __atomic_fetch_add(&mp_readers[e & 1], 1, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&mp_epoch, __ATOMIC_SEQ_CST) == e) return e;
        __atomic_fetch_sub(&mp_readers[e & 1], 1, __ATOMIC_SEQ_CST);   /* (a writer flipped it meanwhile) */
    }
}
static void mp_leave(unsigned e) { __atomic_fetch_sub(&mp_readers[e & 1], 1, __ATOMIC_SEQ_CST); }
/* (uffd_lock held) the new table in place; the old one freed once no reader can still hold it */
static void mp_publish(mp_table *t) {
    mp_table *old = mp_tab;
    __atomic_store_n(&mp_tab, t, __ATOMIC_SEQ_CST);
    const unsigned e = __atomic_load_n(&mp_epoch, __ATOMIC_RELAXED);
    __atomic_store_n(&mp_epoch, e + 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&mp_readers[e & 1], __ATOMIC_SEQ_CST)) sched_yield();
    free(old);
}
static size_t mp_first(const mp_table *t, uintptr_t a) {   /* the first range ending above a */
    size_t lo = 0, hi = t ? t->n : 0;
    while (lo < hi) {
        const size_t m = lo + (hi - lo) / 2;
        if (t->r[m]->hi > a) hi = m;
        else lo = m + 1;
    }
    return lo;
}
static inline uint64_t mp_mask(size_t b0, size_t b1) {   /* bits [b0, b1) of a word */
    return (b1 - b0 >= 64 ? ~0ull : ((1ull << (b1 - b0)) - 1)) << b0;
}
static void mp_set(mp_range *r, size_t p0, size_t p1) {   /* (range lock held) */
    size_t added = 0;
    while (p0 < p1) {
        const size_t w = p0 >> 6, b1 = p1 - (w << 6) < 64 ? p1 - (w << 6) : 64;
        const uint64_t m = mp_mask(p0 & 63, b1);
        const uint64_t old = __atomic_fetch_or(&r->dirty[w], m, __ATOMIC_RELAXED);
        added += (size_t)__builtin_popcountll(m & ~old);
        p0 = (w << 6) + b1;
    }
    if (added) __atomic_fetch_add(&mp_writable, added, __ATOMIC_RELAXED);
}
/* (range lock held) pages [p0, p1) marked written, then made writable; else the whole range. 0: not even that */
static int mp_open(mp_range *r, size_t p0, size_t p1) {
    mp_set(r, p0, p1);
    if (!mprotect((void *)(r->lo + (p0 << 12)), (p1 - p0) << 12, PROT_READ | PROT_WRITE)) return 1;
    mp_set(r, 0, (r->hi - r->lo) >> 12);
    return !mprotect((void *)r->lo, r->hi - r->lo, PROT_READ | PROT_WRITE);
}

static int mp_fault(const os_fault *f) {
    if (f->kind != OS_FAULT_ACCESS) return OS_FAULT_PASS;
#if defined(__x86_64__)
    if (!f->write) return OS_FAULT_PASS;   /* (a read of a watched page never faults: someone else's protection) */
#endif
    const int saved = errno;
    const uintptr_t page = f->addr & ~(uintptr_t)4095;
    int res = OS_FAULT_PASS, found = 0;
    const unsigned e = mp_enter();
    const mp_table *t = __atomic_load_n(&mp_tab, __ATOMIC_ACQUIRE);
    const size_t i = mp_first(t, page);
    if (t && i < t->n && t->r[i]->lo <= page) {
        mp_range *r = t->r[i];
        const size_t pages = (r->hi - r->lo) >> 12;
        size_t p0 = (page - r->lo) >> 12, p1 = p0 + 1;
        if (__atomic_load_n(&mp_writable, __ATOMIC_RELAXED) >= __atomic_load_n(&mp_budget, __ATOMIC_RELAXED)) {
            p0 &= ~(size_t)63;
            p1 = p0 + 64 < pages ? p0 + 64 : pages;
        }
        found = 1;
        mp_lock(r);
        if (mp_open(r, p0, p1)) res = OS_FAULT_RESUME;
        mp_unlock(r);
    }
    mp_leave(e);
    /* A write fault on no watched page: the page may have been unwatched (made writable, then dropped from the table)
       between the fault and this lookup. Resumed once: the write runs again, and faults again if it is not ours. */
    if (found) mp_retry = 0;
    else if (__atomic_load_n(&mp_unwatched, __ATOMIC_ACQUIRE) && mp_retry != page) mp_retry = page, res = OS_FAULT_RESUME;
    else mp_retry = 0;
    errno = saved;
    return res;
}

/* [p, p + n) is about to be written by the kernel (a read(2) into it) or was changed behind the watch's back (zeroed):
   its watched pages marked written and made writable */
static void mp_kernel_write(void *p, size_t n) {
    if (!n) return;
    const uintptr_t lo = (uintptr_t)p & ~(uintptr_t)4095;
    const uintptr_t end = (uintptr_t)p + n < (uintptr_t)p ? UINTPTR_MAX : (uintptr_t)p + n;
    const uintptr_t hi = end > UINTPTR_MAX - 4095 ? UINTPTR_MAX & ~(uintptr_t)4095 : (end + 4095) & ~(uintptr_t)4095;
    const unsigned e = mp_enter();
    const mp_table *t = __atomic_load_n(&mp_tab, __ATOMIC_ACQUIRE);
    for (size_t i = mp_first(t, lo); t && i < t->n && t->r[i]->lo < hi; i++) {
        mp_range *r = t->r[i];
        const uintptr_t a = r->lo > lo ? r->lo : lo, b = r->hi < hi ? r->hi : hi;
        mp_lock(r);
        (void)mp_open(r, (a - r->lo) >> 12, (b - r->lo) >> 12);
        mp_unlock(r);
    }
    mp_leave(e);
}

/* (uffd_lock held) the table without its i-th range; the range itself is the caller's to free (after this, no reader
   holds it) */
static int mp_remove_at(size_t i) {
    const mp_table *t = mp_tab;
    mp_table *nt = (mp_table *)malloc(sizeof *nt + (t->n - 1) * sizeof nt->r[0]);
    if (!nt) return OS_ENOMEM;
    nt->n = t->n - 1;
    memcpy(nt->r, t->r, i * sizeof nt->r[0]);
    memcpy(nt->r + i, t->r + i + 1, (t->n - i - 1) * sizeof nt->r[0]);
    mp_publish(nt);
    return OS_OK;
}

static size_t mp_max_map_count(void) {
    const int fd = open("/proc/sys/vm/max_map_count", O_RDONLY | O_CLOEXEC);
    char buf[32];
    ssize_t k = fd >= 0 ? read(fd, buf, sizeof buf - 1) : -1;
    if (fd >= 0) close(fd);
    if (k <= 0) return 65530;
    buf[k] = 0;
    const unsigned long long v = strtoull(buf, NULL, 10);
    return v ? (size_t)v : 65530;
}

static int watch_ensure(void) {
    const int m = __atomic_load_n(&watch_mode, __ATOMIC_ACQUIRE);
    if (m) return m;
    os_mutex_lock(&uffd_lock);
    if (watch_mode) {
        const int cur = watch_mode;
        os_mutex_unlock(&uffd_lock);
        return cur;
    }
    const int u = mp_forced ? -1 : (int)syscall(SYS_userfaultfd, O_CLOEXEC | O_NONBLOCK | UFFD_USER_MODE_ONLY);
    if (u >= 0) {
        struct uffdio_api api = {
            .api = UFFD_API,
            .features = UFFD_FEATURE_WP_ASYNC | UFFD_FEATURE_WP_UNPOPULATED,
        };
        const int pm = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
        if (ioctl(u, UFFDIO_API, &api) == 0 && pm >= 0) {
            uffd_fd = u;
            pagemap_fd = pm;
            __atomic_store_n(&watch_mode, 1, __ATOMIC_RELEASE);
            os_mutex_unlock(&uffd_lock);
            return 1;
        }
        close(u);
        if (pm >= 0) close(pm);
    }
    /* Fallback: mprotect(PROT_READ) + the runtime's fault handlers (ours asked first), the kernel-write hook */
    const size_t b = mp_forced_budget ? mp_forced_budget : mp_max_map_count() / 4;
    __atomic_store_n(&mp_budget, b, __ATOMIC_RELAXED);
    os_fault_set_watch(mp_fault, mp_kernel_write);
    __atomic_store_n(&watch_mode, 2, __ATOMIC_RELEASE);
    os_mutex_unlock(&uffd_lock);
    return 2;
}

int os_mem_watch_test_fallback(size_t budget) {
    os_mutex_lock(&uffd_lock);
    const int rc = watch_mode ? OS_EINVAL : OS_OK;
    if (!watch_mode) mp_forced = 1, mp_forced_budget = budget;
    os_mutex_unlock(&uffd_lock);
    return rc;
}

int os_mem_watch(void *base, size_t size) {
    if (!base || !size) return OS_EINVAL;
    const uintptr_t addr = (uintptr_t)base;
    if ((addr & 4095u) || (size & 4095u) || addr + size < addr) return OS_EINVAL;
    const int mode = watch_ensure();
    if (mode == 1) {
        struct uffdio_register reg = {
            .range = {.start = (uint64_t)addr, .len = (uint64_t)size},
            .mode = UFFDIO_REGISTER_MODE_WP,
        };
        if (ioctl(uffd_fd, UFFDIO_REGISTER, &reg) != 0) return OS_EFAIL;
        struct uffdio_writeprotect wp = {
            .range = reg.range,
            .mode = UFFDIO_WRITEPROTECT_MODE_WP,
        };
        if (ioctl(uffd_fd, UFFDIO_WRITEPROTECT, &wp) != 0) {
            (void)ioctl(uffd_fd, UFFDIO_UNREGISTER, &reg.range);
            return OS_EFAIL;
        }
        return OS_OK;
    }
    os_mutex_lock(&uffd_lock);
    const mp_table *t = mp_tab;
    const size_t n = t ? t->n : 0, i = mp_first(t, addr);
    if (i < n && t->r[i]->lo < addr + size) {   /* (overlaps a watched range) */
        os_mutex_unlock(&uffd_lock);
        return OS_EINVAL;
    }
    const size_t words = ((size >> 12) + 63) >> 6;
    mp_range *r = (mp_range *)calloc(1, sizeof *r + words * sizeof r->dirty[0]);
    mp_table *nt = (mp_table *)malloc(sizeof *nt + (n + 1) * sizeof nt->r[0]);
    if (!r || !nt) {
        free(r), free(nt);
        os_mutex_unlock(&uffd_lock);
        return OS_ENOMEM;
    }
    r->lo = addr, r->hi = addr + size;
    nt->n = n + 1;
    if (i) memcpy(nt->r, t->r, i * sizeof nt->r[0]);
    nt->r[i] = r;
    if (n > i) memcpy(nt->r + i + 1, t->r + i, (n - i) * sizeof nt->r[0]);
    mp_publish(nt);   /* (before the protection: a fault on it finds the range) */
    if (mprotect(base, size, PROT_READ) != 0) {
        const int e = errno;
        (void)mprotect(base, size, PROT_READ | PROT_WRITE);
        if (mp_remove_at(i) == OS_OK) free(r);
        os_mutex_unlock(&uffd_lock);
        return e == ENOMEM ? OS_ENOMEM : OS_EFAIL;
    }
    os_mutex_unlock(&uffd_lock);
    return OS_OK;
}

int os_mem_unwatch(void *base, size_t size) {
    if (!base || !size) return OS_EINVAL;
    const uintptr_t addr = (uintptr_t)base;
    if ((addr & 4095u) || (size & 4095u)) return OS_EINVAL;
    const int mode = __atomic_load_n(&watch_mode, __ATOMIC_ACQUIRE);
    if (!mode) return OS_OK;
    if (mode == 1) {
        struct uffdio_range range = {.start = (uint64_t)addr, .len = (uint64_t)size};
        struct uffdio_writeprotect wp = {.range = range, .mode = 0};
        (void)ioctl(uffd_fd, UFFDIO_WRITEPROTECT, &wp);
        return ioctl(uffd_fd, UFFDIO_UNREGISTER, &range) == 0 ? OS_OK : OS_EFAIL;
    }
    os_mutex_lock(&uffd_lock);
    const mp_table *t = mp_tab;
    const size_t i = mp_first(t, addr);
    if (!t || i >= t->n || t->r[i]->lo != addr || t->r[i]->hi != addr + size) {
        os_mutex_unlock(&uffd_lock);
        return OS_EINVAL;
    }
    mp_range *r = t->r[i];
    /* writable first, dropped from the table after: a fault taken before this finds the range still, or finds none
       and is resumed once (mp_fault) onto the now writable page */
    __atomic_store_n(&mp_unwatched, 1, __ATOMIC_SEQ_CST);
    const int rc = mprotect(base, size, PROT_READ | PROT_WRITE) ? OS_EFAIL : OS_OK;
    if (mp_remove_at(i) != OS_OK) {   /* (kept, writable: reported as written from here on) */
        mp_lock(r);
        mp_set(r, 0, size >> 12);
        mp_unlock(r);
        os_mutex_unlock(&uffd_lock);
        return OS_ENOMEM;
    }
    size_t bits = 0;   /* (no reader holds r any more) */
    for (size_t w = 0; w < ((size >> 12) + 63) >> 6; w++) bits += (size_t)__builtin_popcountll(r->dirty[w]);
    __atomic_fetch_sub(&mp_writable, bits, __ATOMIC_RELAXED);
    free(r);
    os_mutex_unlock(&uffd_lock);
    return rc;
}

long os_mem_written(void *base, size_t size, uint64_t (*runs)[2], size_t max) {
    if (!base || !size || !runs || !max) return OS_EINVAL;
    const uintptr_t addr = (uintptr_t)base;
    if ((addr & 4095u) || (size & 4095u)) return OS_EINVAL;
    const int mode = __atomic_load_n(&watch_mode, __ATOMIC_ACQUIRE);
    if (!mode) return OS_EINVAL;
    if (mode == 1) {
        const uint64_t lo = (uint64_t)addr, hi = lo + (uint64_t)size;
        struct page_region r[256];
        struct pm_scan_arg a = {
            .size = sizeof a,
            .flags = PM_SCAN_WP_MATCHING,
            .start = lo,
            .end = hi,
            .vec = (uint64_t)(uintptr_t)r,
            .category_mask = PAGE_IS_WRITTEN,
            .return_mask = PAGE_IS_WRITTEN,
        };
        size_t n = 0;
        while (n < max && a.start < a.end) {
            a.vec_len = max - n < 256 ? max - n : 256;
            const long k = ioctl(pagemap_fd, PAGEMAP_SCAN, &a);
            if (k < 0) return OS_EFAIL;
            for (long i = 0; i < k; i++) {
                const uint64_t rlo = r[i].start - lo, rhi = r[i].end - lo;
                if (n && runs[n - 1][1] == rlo) runs[n - 1][1] = rhi;
                else runs[n][0] = rlo, runs[n][1] = rhi, n++;
            }
            if (a.walk_end >= a.end) break;
            a.start = a.walk_end;
        }
        return (long)n;
    }
    /* (uffd_lock held: the table and its ranges stay; the ranges' locks order this against faults and the hook) */
    os_mutex_lock(&uffd_lock);
    const mp_table *t = mp_tab;
    const uintptr_t scan_lo = addr, scan_hi = addr + size;
    size_t n = 0;
    int full = 0;
    for (size_t i = mp_first(t, scan_lo); !full && t && i < t->n && t->r[i]->lo < scan_hi; i++) {
        mp_range *r = t->r[i];
        const uintptr_t rlo = r->lo > scan_lo ? r->lo : scan_lo;
        const uintptr_t rhi = r->hi < scan_hi ? r->hi : scan_hi;
        const size_t p0 = (rlo - r->lo) >> 12, p1 = (rhi - r->lo) >> 12;
        for (size_t w = p0 >> 6; !full && (w << 6) < p1; w++) {
            if (!__atomic_load_n(&r->dirty[w], __ATOMIC_ACQUIRE)) continue;
            const size_t q0 = p0 > (w << 6) ? p0 : (w << 6);
            const size_t q1 = p1 < ((w + 1) << 6) ? p1 : ((w + 1) << 6);
            const uint64_t span = mp_mask(q0 & 63, q1 - (w << 6));
            /* Under the range's lock the bits are stable: each run of dirty pages that fits in runs is re-protected
               before its bits are cleared, so a page is never writable and clean. */
            mp_lock(r);
            uint64_t m = __atomic_load_n(&r->dirty[w], __ATOMIC_RELAXED) & span, take = 0;
            while (m) {
                const unsigned b0 = (unsigned)__builtin_ctzll(m);
                const uint64_t x = m >> b0;
                const unsigned len = ~x ? (unsigned)__builtin_ctzll(~x) : 64u - b0;
                const uint64_t run = mp_mask(b0, b0 + len);
                m &= ~run;
                const uintptr_t pa = r->lo + ((((size_t)w << 6) + b0) << 12);
                const uint64_t off_lo = (uint64_t)(pa - scan_lo), off_hi = off_lo + ((uint64_t)len << 12);
                const int joins = n && runs[n - 1][1] == off_lo;
                if (!joins && n >= max) { full = 1; break; }
                /* (when it cannot be protected again (ENOMEM): reported, and left writable and dirty) */
                if (!mprotect((void *)pa, (size_t)len << 12, PROT_READ)) take |= run;
                if (joins) runs[n - 1][1] = off_hi;
                else runs[n][0] = off_lo, runs[n][1] = off_hi, n++;
            }
            if (take) {
                __atomic_fetch_and(&r->dirty[w], ~take, __ATOMIC_RELEASE);
                __atomic_fetch_sub(&mp_writable, (size_t)__builtin_popcountll(take), __ATOMIC_RELAXED);
            }
            mp_unlock(r);
        }
    }
    os_mutex_unlock(&uffd_lock);
    return (long)n;
}
#endif
