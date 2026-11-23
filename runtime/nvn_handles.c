/* Direct host command-handle table (runtime/nvn_handles.h). */
#include "nvn_handles.h"
#include "os.h"
#include <stdlib.h>
#include <string.h>

static void (*fatal_fn)(const char *fmt, ...);
static void fatal_abort(const char *fmt, ...) { (void)fmt; abort(); }

void nvn_handle_init(void (*fatal)(const char *fmt, ...)) {
    fatal_fn = fatal ? fatal : fatal_abort;
}

static void spin_lock(volatile int32_t *l) {
    for (int n = 0; __atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE);) {
        while (__atomic_load_n(l, __ATOMIC_RELAXED)) {
            if (++n < 64) {
#if defined(__x86_64__) || defined(__i386__)
                __builtin_ia32_pause();
#endif
            } else {
                os_yield();
            }
        }
    }
}
static void spin_unlock(volatile int32_t *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }

static volatile uint64_t st_made, st_live, st_released, st_calls;
void nvn_handle_note_calls(uint64_t n) { __atomic_add_fetch(&st_calls, n, __ATOMIC_RELAXED); }
void nvn_handle_get_stats(nvn_handle_stats *out) {
    out->made = __atomic_load_n(&st_made, __ATOMIC_RELAXED);
    out->live = __atomic_load_n(&st_live, __ATOMIC_RELAXED);
    out->released = __atomic_load_n(&st_released, __ATOMIC_RELAXED);
    out->calls = __atomic_load_n(&st_calls, __ATOMIC_RELAXED);
}

/* ---- handle slots: (gen << 32) | id in never-freed chunks ---- */
typedef struct {
    uint64_t gen;
    void *list;
    uint64_t hw_bytes;
    uint64_t ctl;
    uint32_t next_ctl;   /* intrusive chain in control-memory bucket (0 = end) */
    uint32_t pad;
} hslot;

#define HID_CHUNK_BITS 12u
#define HID_CHUNKS 4096u   /* 16M concurrent handles */
static hslot *hid_chunks[HID_CHUNKS];
static uint32_t hid_next = 1;   /* slot 0 reserved (none) */
static volatile int32_t hid_lock;
static uint32_t *hid_free;
static size_t hid_nfree, hid_cap;
static _Thread_local uint32_t tl_ids[256];
static _Thread_local uint32_t tl_nids;

static hslot *hid_slot(uint32_t id) {
    if (!id || (id >> HID_CHUNK_BITS) >= HID_CHUNKS) return NULL;
    hslot *k = __atomic_load_n(&hid_chunks[id >> HID_CHUNK_BITS], __ATOMIC_ACQUIRE);
    return k ? &k[id & ((1u << HID_CHUNK_BITS) - 1)] : NULL;
}

static uint32_t hid_take(void) {
    if (!tl_nids) {
        spin_lock(&hid_lock);
        while (hid_nfree && tl_nids < 64) tl_ids[tl_nids++] = hid_free[--hid_nfree];
        if (!tl_nids) {
            const uint32_t first = hid_next;
            if (((first + 64) >> HID_CHUNK_BITS) >= HID_CHUNKS) {
                spin_unlock(&hid_lock);
                (fatal_fn ? fatal_fn : fatal_abort)("nvn: command handles: more than %u live at once", HID_CHUNKS << HID_CHUNK_BITS);
            }
            hid_next += 64;
            for (uint32_t i = 0; i < 64; i++) {
                const uint32_t id = first + 63 - i, ch = id >> HID_CHUNK_BITS;
                if (!hid_chunks[ch]) {
                    hslot *k = (hslot *)calloc((size_t)1 << HID_CHUNK_BITS, sizeof *k);
                    if (!k) (fatal_fn ? fatal_fn : fatal_abort)("nvn: command handle table OOM");
                    for (uint32_t j = 0; j < (1u << HID_CHUNK_BITS); j++) k[j].gen = 1, k[j].ctl = ~0ull;
                    __atomic_store_n(&hid_chunks[ch], k, __ATOMIC_RELEASE);
                }
                tl_ids[tl_nids++] = id;
            }
        }
        spin_unlock(&hid_lock);
    }
    return tl_ids[--tl_nids];
}

static void hid_give(uint32_t id) {
    if (tl_nids < 256) {
        tl_ids[tl_nids++] = id;
        return;
    }
    spin_lock(&hid_lock);
    while (tl_nids > 128) {
        if (hid_nfree == hid_cap) {
            hid_cap = hid_cap ? hid_cap * 2 : 4096;
            hid_free = (uint32_t *)realloc(hid_free, hid_cap * sizeof *hid_free);
            if (!hid_free) (fatal_fn ? fatal_fn : fatal_abort)("nvn: command handle table OOM");
        }
        hid_free[hid_nfree++] = tl_ids[--tl_nids];
    }
    spin_unlock(&hid_lock);
    tl_ids[tl_nids++] = id;
}

/* ---- control-memory index: 64 KiB buckets, 256 buckets per spinlock ---- */
#define CTL_SHIFT 16u
#define CTL_BUCKETS 65536u
#define CTL_PER_LOCK 256u
static uint32_t ctl_head[CTL_BUCKETS];
static volatile int32_t ctl_lock[CTL_BUCKETS / CTL_PER_LOCK];
static unsigned ctl_bucket(uint64_t ctl) { return (unsigned)(ctl >> CTL_SHIFT) & (CTL_BUCKETS - 1); }

uint64_t nvn_handle_publish(void *list, uint64_t hw_bytes, uint64_t ctl) {
    const uint32_t id = hid_take();
    hslot *s = hid_slot(id);
    s->hw_bytes = hw_bytes;
    s->ctl = ctl;
    s->next_ctl = 0;
    const uint64_t gen = __atomic_load_n(&s->gen, __ATOMIC_RELAXED);
    __atomic_store_n(&s->list, list, __ATOMIC_RELEASE);
    if (ctl != ~0ull) {
        const unsigned b = ctl_bucket(ctl);
        volatile int32_t *lk = &ctl_lock[b / CTL_PER_LOCK];
        spin_lock(lk);
        s->next_ctl = ctl_head[b];
        __atomic_store_n(&ctl_head[b], id, __ATOMIC_RELEASE);
        spin_unlock(lk);
    }
    __atomic_add_fetch(&st_made, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&st_live, 1, __ATOMIC_RELAXED);
    return (gen << 32) | id;
}

void *nvn_handle_lookup(uint64_t handle, uint64_t *hw_bytes) {
    const uint32_t id = (uint32_t)handle;
    const uint32_t want = (uint32_t)(handle >> 32);
    hslot *s = hid_slot(id);
    if (!s || !want) return NULL;
    const uint64_t g = __atomic_load_n(&s->gen, __ATOMIC_ACQUIRE);
    void *list = __atomic_load_n(&s->list, __ATOMIC_ACQUIRE);
    const uint64_t hw = s->hw_bytes;
    if ((uint32_t)g != want || !list || __atomic_load_n(&s->gen, __ATOMIC_ACQUIRE) != g) return NULL;
    if (hw_bytes) *hw_bytes = hw;
    return list;
}

static void *retire_slot(uint32_t id, hslot *s) {
    void *list = __atomic_exchange_n(&s->list, NULL, __ATOMIC_ACQ_REL);
    if (!list) return NULL;
    s->ctl = ~0ull;
    s->next_ctl = 0;
    uint64_t g = __atomic_load_n(&s->gen, __ATOMIC_RELAXED) + 1;
    if (!(uint32_t)g) g++;
    __atomic_store_n(&s->gen, (uint64_t)(uint32_t)g, __ATOMIC_RELEASE);
    hid_give(id);
    __atomic_sub_fetch(&st_live, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&st_released, 1, __ATOMIC_RELAXED);
    return list;
}

void nvn_handle_release_range(uint64_t lo, uint64_t hi, nvn_handle_release_fn on_release) {
    if (hi <= lo) return;
    const uint64_t blocks = ((hi - 1) >> CTL_SHIFT) - (lo >> CTL_SHIFT) + 1;
    const uint64_t steps = blocks > CTL_BUCKETS ? CTL_BUCKETS : blocks;
    void *batch[256];
    size_t nbatch = 0;
    volatile int32_t *held = NULL;
    for (uint64_t k = 0; k < steps; k++) {
        const unsigned b = blocks > CTL_BUCKETS ? (unsigned)k : ctl_bucket(((lo >> CTL_SHIFT) + k) << CTL_SHIFT);
        if (!__atomic_load_n(&ctl_head[b], __ATOMIC_RELAXED)) continue;
        volatile int32_t *lk = &ctl_lock[b / CTL_PER_LOCK];
        if (lk != held) {
            if (held) spin_unlock(held);
            if (nbatch) {
                if (on_release) for (size_t i = 0; i < nbatch; i++) on_release(batch[i]);
                nbatch = 0;
            }
            spin_lock(lk);
            held = lk;
        }
        uint32_t *pn = &ctl_head[b];
        while (*pn) {
            const uint32_t id = *pn;
            hslot *s = hid_slot(id);
            if (s->ctl < lo || s->ctl >= hi) {
                pn = &s->next_ctl;
                continue;
            }
            *pn = s->next_ctl;
            void *list = retire_slot(id, s);
            if (list) {
                if (nbatch == 256) {
                    spin_unlock(held);
                    held = NULL;
                    if (on_release) for (size_t i = 0; i < nbatch; i++) on_release(batch[i]);
                    nbatch = 0;
                    spin_lock(lk);
                    held = lk;
                    pn = &ctl_head[b];   /* re-walk bucket after dropping lock */
                }
                batch[nbatch++] = list;
            }
        }
    }
    if (held) spin_unlock(held);
    if (on_release) for (size_t i = 0; i < nbatch; i++) on_release(batch[i]);
}

void nvn_handle_finalize(uint64_t handle, nvn_handle_release_fn on_release) {
    const uint32_t id = (uint32_t)handle;
    const uint32_t want = (uint32_t)(handle >> 32);
    hslot *s = hid_slot(id);
    if (!s || !want) return;
    const uint64_t g = __atomic_load_n(&s->gen, __ATOMIC_ACQUIRE);
    if ((uint32_t)g != want || !__atomic_load_n(&s->list, __ATOMIC_ACQUIRE)) return;
    const uint64_t ctl = s->ctl;
    void *list = NULL;
    if (ctl != ~0ull) {
        const unsigned b = ctl_bucket(ctl);
        volatile int32_t *lk = &ctl_lock[b / CTL_PER_LOCK];
        spin_lock(lk);
        if ((uint32_t)__atomic_load_n(&s->gen, __ATOMIC_ACQUIRE) == want) {
            for (uint32_t *pn = &ctl_head[b]; *pn;) {
                if (*pn == id) { *pn = s->next_ctl; break; }
                pn = &hid_slot(*pn)->next_ctl;
            }
            list = retire_slot(id, s);
        }
        spin_unlock(lk);
    } else {
        list = retire_slot(id, s);
    }
    if (list && on_release) on_release(list);
}
