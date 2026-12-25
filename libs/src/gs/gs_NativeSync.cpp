#include "nn/gs/gs_NativeSync.h"

#include <algorithm>

#include "host/host_Clock.h"
#include "nn/gs/gs_VideoFences.h"

namespace nn::gs {

bool TryWaitNativeSync(const NativeSyncHandle& sync) { return GetVideoFences().IsReached(sync); }

bool TimedWaitNativeSync(const NativeSyncHandle& sync, s64 timeout) {
    constexpr s64 kPollNs = 1000000;
    const s64 deadline = host::NowNs() + std::max<s64>(timeout, 0);
    while (!TryWaitNativeSync(sync)) {
        const s64 left = deadline - host::NowNs();
        if (left <= 0) return false;
        host::SleepNs(std::min(left, kPollNs));
    }
    return true;
}

}  // namespace nn::gs
