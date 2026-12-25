#include "ounce/ounce_FrameWhole.h"

#include <atomic>
#include <cstdint>

#include "hos.h"
#include "nn/os/os_Mutex.h"
#include "ounce/ounce_Settings.h"

extern volatile uint32_t hos_frame_seconds_bits;

namespace {

constexpr int kFrameWholeSlots = 64;

struct FrameWholeState {
    u64 at[kFrameWholeSlots] = {};
    f32 rem[kFrameWholeSlots] = {};
    u32 used[kFrameWholeSlots] = {};
    u32 calls = 0;
};

u32 Cut(f32 f) {
    if (!(f > 0.0f)) return 0;
    if (f >= 2147483648.0f) return 0x7fffffffu;
    return static_cast<u32>(f);
}

u32 Step(FrameWholeState& w, u64 at, f32 amount, bool carry) {
    if (!carry || !(amount > 0.0f) || amount >= 2147483648.0f) return Cut(amount);
    w.calls++;
    int slot = -1;
    int oldest = 0;
    for (int i = 0; i < kFrameWholeSlots; ++i) {
        if (w.at[i] == at) {
            slot = i;
            break;
        }
        if (w.used[i] < w.used[oldest]) oldest = i;
    }
    if (slot < 0) {
        slot = oldest;
        w.at[slot] = at;
        w.rem[slot] = 0.0f;
    }
    w.used[slot] = w.calls;
    const f32 sum = w.rem[slot] + amount;
    const u32 whole = Cut(sum);
    w.rem[slot] = sum - static_cast<f32>(whole);
    return whole;
}

nn::os::MutexType& GetMutex() {
    static nn::os::MutexType s_mutex = [] {
        nn::os::MutexType m{};
        nn::os::InitializeMutex(&m, false, 0);
        return m;
    }();
    return s_mutex;
}

FrameWholeState g_state;

}  // namespace

extern "C" uint32_t hos_frame_whole_of(uint64_t at, float amount) {
    nn::os::MutexType& mutex = GetMutex();
    nn::os::LockMutex(&mutex);
    const bool carry = __atomic_load_n(&hos_frame_seconds_bits, __ATOMIC_RELAXED) != 0;
    const u32 whole = Step(g_state, at, amount, carry);
    nn::os::UnlockMutex(&mutex);

    static int on = -1;
    static std::atomic<long> calls{0};
    if (on < 0) on = setting_bool(SET_DBG_WHOLE);
    if (on) {
        const long n = calls.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n <= 8 || n % 600 == 0) {
            hos_log("whole: call %ld counter %#llx amount %.4f took %u", n,
                    static_cast<unsigned long long>(at), static_cast<double>(amount), whole);
        }
    }
    return whole;
}

namespace ounce {

u32 WholeFrames(const void* pCounter, f32 frames) {
    return hos_frame_whole_of(reinterpret_cast<uint64_t>(pCounter), frames);
}

}  // namespace ounce
