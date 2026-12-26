#include "ounce/ounce_Diagnostics.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <mutex>

#include "hos.h"
#include "ounce/ounce_Settings.h"
#include "ounce_Scenario.h"
#include "ounce_Scene.h"
#include "vk_list_api.h"

extern "C" int game_frozen_frames(void);   // (runtime/game_hooks.h: the game's, games/oot/patches/oot_probes.c)

namespace ounce {

void CountStep(s32 step) {
    static std::atomic<s32> counts[10]{};
    static const char* const kNames[10] = {
        "step 0", "step 1", "step 2", "step 3", "step 4",
        "step 5", "step 6", "step 7", "step 8", "step 9",
    };
    if (step < 0 || step >= 10) return;
    // (the first call logged, then every 100th with debug.logpatch)
    static const bool each = hos_log_switch(SET_DBG_LOGPATCH);
    const s32 k = counts[step].fetch_add(1, std::memory_order_relaxed) + 1;
    if (k % 100 == 1 && (k == 1 || each)) hos_log("frame spine: %s: %d calls by libs", kNames[step], k);
}

// Logged when a count reaches the next power of ten, so a run says whether (and how much) vfx were made and drawn; and
// added to the counts, which a scenario's asserts read (ounce_Scenario.h), with the emitter set's name
void CountVfx(s32 count, s64 amount, const char* pEffect) {
    static std::atomic<s64> totals[6]{};
    static const char* const kNames[6] = {
        "emitter sets created", "emitter sets drawn", "renderer draws", "particles drawn", "stripe draws",
        "compute emitters queued",
    };
    if (count < 0 || count >= 6 || amount <= 0) return;
    GetVfxCounts().Add(static_cast<VfxCount>(count), amount, pEffect);
    const s64 before = totals[count].fetch_add(amount, std::memory_order_relaxed);
    s64 next = 1;
    while (next <= before) next *= 10;
    if (before + amount >= next) hos_log("vfx count: %s %lld", kNames[count], static_cast<long long>(before + amount));
}

bool WorldFrozen() { return game_frozen_frames() >= 0; }
void FinishGpu() { gpu_finish(); }

namespace {
// (the marks made, and the last one reached)
constinit std::atomic<u64> s_GpuMark{0}, s_GpuMarkReached{0};
}  // namespace

void MarkGpuAnswers() {
    gpu_mark();
    s_GpuMark.fetch_add(1, std::memory_order_release);
}
void WaitGpuAnswers() {
    const u64 mark = s_GpuMark.load(std::memory_order_acquire);
    if (s_GpuMarkReached.load(std::memory_order_acquire) == mark) return;
    gpu_mark_wait();
    s_GpuMarkReached.store(mark, std::memory_order_release);
}
void CountSceneMessage() { GetScene().OnMessage(); }

// Once an id (OUNCE_DEVIATION): a run's log says which of the known deviations from the game it went through
void DeviationRan(const char* pId) { hos_log("deviation: %s (games/oot/deviations.tsv)", pId); }

namespace {

u32 Mix(u32 h, u32 v) {
    h ^= v * 0xcc9e2d51u;
    h = (h << 13 | h >> 19) * 5u + 0xe6546b64u;
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    return h;
}

struct VfxSeeds {
    std::mutex mutex;
    struct Name { u32 hash = 0, made = 0; } names[1024];
    struct Set { const void* pSet = nullptr; u32 seed = 0, emitters = 0; } sets[4096];
    u32 base = 0;
};
VfxSeeds& Seeds() {
    static VfxSeeds s;
    return s;
}
bool StableSeeds() {
    static const bool on = setting_int(SET_DBG_RAND) == 1;
    return on;
}

}  // namespace

void StableVfxSetSeed(const void* pSet, const char* pName, u32* pSeed) {
    if (!StableSeeds()) return;
    VfxSeeds& s = Seeds();
    u32 hash = 2166136261u;
    for (const char* p = pName != nullptr ? pName : ""; *p != 0; p++) hash = (hash ^ static_cast<u8>(*p)) * 16777619u;
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.base == 0) {
        const char* pBase = setting_str(SET_DBG_SEED);
        s.base = Mix(0x9e3779b9u, pBase != nullptr && *pBase != 0 ? static_cast<u32>(strtoull(pBase, nullptr, 0)) : 0u);
    }
    u32 i = hash & 1023u;
    while (s.names[i].made != 0 && s.names[i].hash != hash) i = (i + 1) & 1023u;
    s.names[i].hash = hash;
    const u32 rank = s.names[i].made++;
    *pSeed = Mix(Mix(s.base, hash), rank);
    u32 k = static_cast<u32>(reinterpret_cast<uintptr_t>(pSet) >> 4) & 4095u;
    while (s.sets[k].pSet != nullptr && s.sets[k].pSet != pSet) k = (k + 1) & 4095u;
    s.sets[k] = {pSet, *pSeed, 0};
}

void StableVfxModuleSeed(const void* pSet, u32* pSeed) {
    if (!StableSeeds()) return;
    VfxSeeds& s = Seeds();
    std::lock_guard<std::mutex> lock(s.mutex);
    u32 k = static_cast<u32>(reinterpret_cast<uintptr_t>(pSet) >> 4) & 4095u;
    for (u32 n = 0; n < 4096u && s.sets[k].pSet != nullptr; n++, k = (k + 1) & 4095u)
        if (s.sets[k].pSet == pSet) {
            *pSeed = Mix(s.sets[k].seed, ++s.sets[k].emitters);
            return;
        }
}

}  // namespace ounce
