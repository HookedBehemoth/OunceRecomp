/* Direct host command-handle table (nvn_handles.h). */
#include "nvn_handles.h"
#include "os.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void (*g_fatal_fn)(const char* fmt, ...) = nullptr;
void FatalAbort(const char* fmt, ...) {
    std::va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    std::fputs("\n", stderr);
    va_end(ap);
    std::abort();
}

void SpinLock(volatile int32_t* l) {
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

void SpinUnlock(volatile int32_t* l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }

volatile uint64_t g_made = 0;
volatile uint64_t g_live = 0;
volatile uint64_t g_released = 0;
volatile uint64_t g_calls = 0;

struct HandleSlot {
    uint64_t gen;
    void* list;
    uint64_t hw_bytes;
    uint64_t ctl;
    uint32_t next_ctl;
    uint32_t pad;
};

constexpr uint32_t kChunkBits = 12u;
constexpr uint32_t kChunks = 4096u;
HandleSlot* g_chunks[kChunks];
uint32_t g_next_id = 1;
volatile int32_t g_hid_lock = 0;
uint32_t* g_free_ids = nullptr;
size_t g_nfree = 0;
size_t g_cap = 0;
thread_local uint32_t tl_ids[256];
thread_local uint32_t tl_nids = 0;

HandleSlot* GetSlot(uint32_t id) {
    if (!id || (id >> kChunkBits) >= kChunks) return nullptr;
    HandleSlot* k = __atomic_load_n(&g_chunks[id >> kChunkBits], __ATOMIC_ACQUIRE);
    return k ? &k[id & ((1u << kChunkBits) - 1)] : nullptr;
}

uint32_t TakeId() {
    if (!tl_nids) {
        SpinLock(&g_hid_lock);
        while (g_nfree && tl_nids < 64) tl_ids[tl_nids++] = g_free_ids[--g_nfree];
        if (!tl_nids) {
            const uint32_t first = g_next_id;
            if (((first + 64) >> kChunkBits) >= kChunks) {
                SpinUnlock(&g_hid_lock);
                (g_fatal_fn ? g_fatal_fn : FatalAbort)("nvn: command handles: more than %u live at once", kChunks << kChunkBits);
            }
            g_next_id += 64;
            for (uint32_t i = 0; i < 64; ++i) {
                const uint32_t id = first + 63 - i;
                const uint32_t ch = id >> kChunkBits;
                if (!g_chunks[ch]) {
                    auto* k = static_cast<HandleSlot*>(std::calloc(size_t{1} << kChunkBits, sizeof(HandleSlot)));
                    if (!k) (g_fatal_fn ? g_fatal_fn : FatalAbort)("nvn: command handle table OOM");
                    for (uint32_t j = 0; j < (1u << kChunkBits); ++j) {
                        k[j].gen = 1;
                        k[j].ctl = ~0ull;
                    }
                    __atomic_store_n(&g_chunks[ch], k, __ATOMIC_RELEASE);
                }
                tl_ids[tl_nids++] = id;
            }
        }
        SpinUnlock(&g_hid_lock);
    }
    return tl_ids[--tl_nids];
}

void GiveId(uint32_t id) {
    if (tl_nids < 256) {
        tl_ids[tl_nids++] = id;
        return;
    }
    SpinLock(&g_hid_lock);
    while (tl_nids > 128) {
        if (g_nfree == g_cap) {
            g_cap = g_cap ? g_cap * 2 : 4096;
            g_free_ids = static_cast<uint32_t*>(std::realloc(g_free_ids, g_cap * sizeof *g_free_ids));
            if (!g_free_ids) (g_fatal_fn ? g_fatal_fn : FatalAbort)("nvn: command handle table OOM");
        }
        g_free_ids[g_nfree++] = tl_ids[--tl_nids];
    }
    SpinUnlock(&g_hid_lock);
    tl_ids[tl_nids++] = id;
}

constexpr uint32_t kCtlShift = 16u;
constexpr uint32_t kCtlBuckets = 65536u;
constexpr uint32_t kCtlPerLock = 256u;
uint32_t g_ctl_head[kCtlBuckets];
volatile int32_t g_ctl_lock[kCtlBuckets / kCtlPerLock];

unsigned CtlBucket(uint64_t ctl) { return static_cast<unsigned>(ctl >> kCtlShift) & (kCtlBuckets - 1); }

void* RetireSlot(uint32_t id, HandleSlot* s) {
    void* list = __atomic_exchange_n(&s->list, nullptr, __ATOMIC_ACQ_REL);
    if (!list) return nullptr;
    s->ctl = ~0ull;
    s->next_ctl = 0;
    uint64_t g = __atomic_load_n(&s->gen, __ATOMIC_RELAXED) + 1;
    if (!static_cast<uint32_t>(g)) g++;
    __atomic_store_n(&s->gen, static_cast<uint64_t>(static_cast<uint32_t>(g)), __ATOMIC_RELEASE);
    GiveId(id);
    __atomic_sub_fetch(&g_live, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&g_released, 1, __ATOMIC_RELAXED);
    return list;
}

}  // namespace

extern "C" {

void nvn_handle_init(void (*fatal)(const char* fmt, ...)) { g_fatal_fn = fatal ? fatal : FatalAbort; }

void nvn_handle_note_calls(uint64_t n) { __atomic_add_fetch(&g_calls, n, __ATOMIC_RELAXED); }

void nvn_handle_get_stats(nvn_handle_stats* out) {
    out->made = __atomic_load_n(&g_made, __ATOMIC_RELAXED);
    out->live = __atomic_load_n(&g_live, __ATOMIC_RELAXED);
    out->released = __atomic_load_n(&g_released, __ATOMIC_RELAXED);
    out->calls = __atomic_load_n(&g_calls, __ATOMIC_RELAXED);
}

uint64_t nvn_handle_publish(void* list, uint64_t hw_bytes, uint64_t ctl) {
    const uint32_t id = TakeId();
    HandleSlot* s = GetSlot(id);
    s->hw_bytes = hw_bytes;
    s->ctl = ctl;
    s->next_ctl = 0;
    const uint64_t gen = __atomic_load_n(&s->gen, __ATOMIC_RELAXED);
    __atomic_store_n(&s->list, list, __ATOMIC_RELEASE);
    if (ctl != ~0ull) {
        const unsigned b = CtlBucket(ctl);
        volatile int32_t* lk = &g_ctl_lock[b / kCtlPerLock];
        SpinLock(lk);
        s->next_ctl = g_ctl_head[b];
        __atomic_store_n(&g_ctl_head[b], id, __ATOMIC_RELEASE);
        SpinUnlock(lk);
    }
    __atomic_add_fetch(&g_made, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&g_live, 1, __ATOMIC_RELAXED);
    return (gen << 32) | id;
}

void* nvn_handle_lookup(uint64_t handle, uint64_t* hw_bytes) {
    const uint32_t id = static_cast<uint32_t>(handle);
    const uint32_t want = static_cast<uint32_t>(handle >> 32);
    HandleSlot* s = GetSlot(id);
    if (!s || !want) return nullptr;
    const uint64_t g = __atomic_load_n(&s->gen, __ATOMIC_ACQUIRE);
    void* list = __atomic_load_n(&s->list, __ATOMIC_ACQUIRE);
    const uint64_t hw = s->hw_bytes;
    if (static_cast<uint32_t>(g) != want || !list || __atomic_load_n(&s->gen, __ATOMIC_ACQUIRE) != g) return nullptr;
    if (hw_bytes) *hw_bytes = hw;
    return list;
}

void nvn_handle_release_range(uint64_t lo, uint64_t hi, nvn_handle_release_fn on_release) {
    if (hi <= lo) return;
    const uint64_t blocks = ((hi - 1) >> kCtlShift) - (lo >> kCtlShift) + 1;
    const uint64_t steps = blocks > kCtlBuckets ? kCtlBuckets : blocks;
    void* batch[256];
    size_t nbatch = 0;
    volatile int32_t* held = nullptr;
    for (uint64_t k = 0; k < steps; ++k) {
        const unsigned b = blocks > kCtlBuckets ? static_cast<unsigned>(k) : CtlBucket(((lo >> kCtlShift) + k) << kCtlShift);
        if (!__atomic_load_n(&g_ctl_head[b], __ATOMIC_RELAXED)) continue;
        volatile int32_t* lk = &g_ctl_lock[b / kCtlPerLock];
        if (lk != held) {
            if (held) SpinUnlock(held);
            if (nbatch) {
                if (on_release) {
                    for (size_t i = 0; i < nbatch; ++i) on_release(batch[i]);
                }
                nbatch = 0;
            }
            SpinLock(lk);
            held = lk;
        }
        uint32_t* pn = &g_ctl_head[b];
        while (*pn) {
            const uint32_t id = *pn;
            HandleSlot* s = GetSlot(id);
            if (s->ctl < lo || s->ctl >= hi) {
                pn = &s->next_ctl;
                continue;
            }
            *pn = s->next_ctl;
            void* list = RetireSlot(id, s);
            if (list) {
                if (nbatch == 256) {
                    SpinUnlock(held);
                    held = nullptr;
                    if (on_release) {
                        for (size_t i = 0; i < nbatch; ++i) on_release(batch[i]);
                    }
                    nbatch = 0;
                    SpinLock(lk);
                    held = lk;
                    pn = &g_ctl_head[b];
                }
                batch[nbatch++] = list;
            }
        }
    }
    if (held) SpinUnlock(held);
    if (on_release) {
        for (size_t i = 0; i < nbatch; ++i) on_release(batch[i]);
    }
}

void nvn_handle_finalize(uint64_t handle, nvn_handle_release_fn on_release) {
    const uint32_t id = static_cast<uint32_t>(handle);
    const uint32_t want = static_cast<uint32_t>(handle >> 32);
    HandleSlot* s = GetSlot(id);
    if (!s || !want) return;
    const uint64_t g = __atomic_load_n(&s->gen, __ATOMIC_ACQUIRE);
    if (static_cast<uint32_t>(g) != want || !__atomic_load_n(&s->list, __ATOMIC_ACQUIRE)) return;
    const uint64_t ctl = s->ctl;
    void* list = nullptr;
    if (ctl != ~0ull) {
        const unsigned b = CtlBucket(ctl);
        volatile int32_t* lk = &g_ctl_lock[b / kCtlPerLock];
        SpinLock(lk);
        if (static_cast<uint32_t>(__atomic_load_n(&s->gen, __ATOMIC_ACQUIRE)) == want) {
            for (uint32_t* pn = &g_ctl_head[b]; *pn;) {
                if (*pn == id) {
                    *pn = s->next_ctl;
                    break;
                }
                pn = &GetSlot(*pn)->next_ctl;
            }
            list = RetireSlot(id, s);
        }
        SpinUnlock(lk);
    } else {
        list = RetireSlot(id, s);
    }
    if (list && on_release) on_release(list);
}

}  // extern "C"
