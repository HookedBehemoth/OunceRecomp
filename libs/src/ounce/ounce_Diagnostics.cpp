#include "ounce/ounce_Diagnostics.h"

#include <atomic>

#include "hos.h"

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
// added to the runtime's counts, which a scenario's asserts read (runtime/scenario.c), with the emitter set's name
void CountVfx(s32 count, s64 amount, const char* pEffect) {
    static std::atomic<s64> totals[6]{};
    static const char* const kNames[6] = {
        "emitter sets created", "emitter sets drawn", "renderer draws", "particles drawn", "stripe draws",
        "compute emitters queued",
    };
    if (count < 0 || count >= 6 || amount <= 0) return;
    hos_count(count, amount, pEffect);
    const s64 before = totals[count].fetch_add(amount, std::memory_order_relaxed);
    s64 next = 1;
    while (next <= before) next *= 10;
    if (before + amount >= next) hos_log("vfx count: %s %lld", kNames[count], static_cast<long long>(before + amount));
}

// Once an id (OUNCE_DEVIATION): a run's log says which of the known deviations from the game it went through
void DeviationRan(const char* pId) { hos_log("deviation: %s (games/oot/deviations.tsv)", pId); }

}  // namespace ounce
