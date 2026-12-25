#include "ounce/ounce_Passes.h"

#include <atomic>
#include <cstring>

#include "hos.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "renderer.h"
#include "ounce/ounce_Settings.h"

extern volatile int64_t hos_present_count;

namespace {

struct PassStats {
    std::atomic<int64_t> asked{0};
    std::atomic<int64_t> early{0};
    std::atomic<int64_t> inl[2]{};
    std::atomic<int64_t> inlNoJobs[2]{};
    std::atomic<int64_t> inlNoList{0};
};

PassStats g_stats;

constexpr int kMaxKeys = 256;
struct KeyEntry {
    uint64_t key = 0;
    uint64_t hash = 0;
};
KeyEntry g_keys[kMaxKeys];
int g_nkeys = 0;

nn::os::ReaderWriterLockType& KeysLock() {
    static nn::os::ReaderWriterLockType s_lock{};
    return s_lock;
}

uint64_t KeyHash(uint64_t a) {
    if (!hos_guest_range(a, 0x70)) return 0;
    const auto* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(a));
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < 0x70; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h | 1;
}

void KeyNote(uint64_t key) {
    const uint64_t h = KeyHash(key);
    if (!h) return;
    auto& lock = KeysLock();
    nn::os::AcquireReadLock(&lock);
    int found = 0;
    for (int i = 0; i < g_nkeys; ++i) {
        if (g_keys[i].key == key) {
            found = g_keys[i].hash == h ? 1 : 2;
            break;
        }
    }
    nn::os::ReleaseReadLock(&lock);
    if (found == 1) return;

    nn::os::AcquireWriteLock(&lock);
    int i = 0;
    for (; i < g_nkeys; ++i) {
        if (g_keys[i].key == key) break;
    }
    if (i == g_nkeys && g_nkeys < kMaxKeys) ++g_nkeys;
    if (i < kMaxKeys) {
        g_keys[i].key = key;
        g_keys[i].hash = h;
    }
    nn::os::ReleaseWriteLock(&lock);
}

int KeysByBytes(uint64_t a, uint64_t* out, int cap) {
    const uint64_t h = KeyHash(a);
    int k = 0;
    auto& lock = KeysLock();
    nn::os::AcquireReadLock(&lock);
    for (int i = 0; i < g_nkeys && k < cap; ++i) {
        if (g_keys[i].hash == h) out[k++] = g_keys[i].key;
    }
    nn::os::ReleaseReadLock(&lock);
    return k;
}

int KeyKnown(uint64_t key) {
    int k = 0;
    auto& lock = KeysLock();
    nn::os::AcquireReadLock(&lock);
    for (int i = 0; i < g_nkeys; ++i) {
        if (g_keys[i].key == key) {
            k = 1;
            break;
        }
    }
    nn::os::ReleaseReadLock(&lock);
    return k;
}

void InlinePass(int site, int nk, const uint64_t* ks, uint64_t drawctx) {
    static int on0 = -1;
    if (on0 < 0) on0 = setting_bool(SET_DBG_CAPTURE);
    if (on0) {
        hos_log("capture: inline site %d reached with %d keys at present %lld", site, nk,
                static_cast<long long>(hos_present_count));
    }
    if (!nk) {
        g_stats.inlNoJobs[site].fetch_add(1, std::memory_order_relaxed);
        return;
    }
    static int on = -1;
    if (on < 0) on = setting_bool(SET_DBG_CAPTURE);
    for (int i = 0; on && i < nk; ++i) {
        hos_log("capture: inline pass (site %d): key %#llx at present %lld", site,
                static_cast<unsigned long long>(ks[i]), static_cast<long long>(hos_present_count));
    }
    const uint64_t cmd = hos_guest_range(drawctx + 216, 8)
                             ? *reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(drawctx + 216))
                             : 0;
    void* list = nn::gfx::CommandBuffer(reinterpret_cast<NvnCommandBufferObject*>(cmd)).GetOpenList();
    if (!list) g_stats.inlNoList.fetch_add(1, std::memory_order_relaxed);
    for (int i = 0; i < nk; ++i) gpu_pass_inline(list, ks[i]);
    g_stats.inl[site].fetch_add(1, std::memory_order_relaxed);
}

}  // namespace

extern "C" {

void ounce_passes_inline_job(uint64_t key, uint64_t drawctx) { InlinePass(0, KeyKnown(key), &key, drawctx); }

void ounce_passes_inline_key(uint64_t key_copy, uint64_t drawctx) {
    uint64_t ks[8];
    InlinePass(1, KeysByBytes(key_copy, ks, 8), ks, drawctx);
}

void passes_log(double frames) {
    static int64_t last[8];
    const int64_t now[8] = {
        g_stats.asked.load(std::memory_order_relaxed),
        g_stats.early.load(std::memory_order_relaxed),
        g_stats.inl[0].load(std::memory_order_relaxed),
        g_stats.inl[1].load(std::memory_order_relaxed),
        g_stats.inlNoJobs[0].load(std::memory_order_relaxed),
        g_stats.inlNoJobs[1].load(std::memory_order_relaxed),
        g_stats.inlNoList.load(std::memory_order_relaxed),
        g_nkeys,
    };
    hos_log("direct patch passes (f_80084de0 entry, f_80681320's calls in f_806688c0 and f_8028a2a0): a frame: recorder asked "
            "%.2f, early returns %.2f; inline passes of recorder keys %.2f (f_806688c0) %.2f (f_8028a2a0); inline passes no "
            "recorder asked for %.2f / %.2f; with no list %lld; %lld keys noted",
            (now[0] - last[0]) / frames, (now[1] - last[1]) / frames, (now[2] - last[2]) / frames,
            (now[3] - last[3]) / frames, (now[4] - last[4]) / frames, (now[5] - last[5]) / frames,
            static_cast<long long>(now[6]), static_cast<long long>(now[7]));
    std::memcpy(last, now, sizeof last);
}

}  // extern "C"

namespace ounce {

bool KnowsPass(const gsys::RenderPassKey& passKey) {
    const uint64_t key = reinterpret_cast<uint64_t>(&passKey);
    KeyNote(key);
    g_stats.asked.fetch_add(1, std::memory_order_relaxed);
    if (gpu_pass_known(key)) return true;
    g_stats.early.fetch_add(1, std::memory_order_relaxed);
    static int on = -1;
    if (on < 0) on = setting_bool(SET_DBG_CAPTURE);
    if (on) {
        hos_log("capture: recorder early return: key %#llx (bytes %#llx) at present %lld",
                static_cast<unsigned long long>(key), static_cast<unsigned long long>(KeyHash(key)),
                static_cast<long long>(hos_present_count));
    }
    return false;
}

void InlinePassNote(const void* pKey, void* pHolder, u32 isViewPass) {
    const uint64_t key = reinterpret_cast<uint64_t>(pKey);
    const uint64_t drawctx = reinterpret_cast<uint64_t>(pHolder);
    if (isViewPass) ounce_passes_inline_job(key, drawctx);
    else ounce_passes_inline_key(key, drawctx);
}

}  // namespace ounce
