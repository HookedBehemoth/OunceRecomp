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
    const s32 k = counts[step].fetch_add(1, std::memory_order_relaxed) + 1;
    if (k % 100 == 1) hos_log("frame spine: %s: %d calls by libs", kNames[step], k);
}

}  // namespace ounce
