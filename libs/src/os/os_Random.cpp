#include "nn/os/os_Random.h"

#include <atomic>

namespace nn::os {

void GenerateRandomBytes(u8* pOut, u64 size) {
    constexpr u64 kStep = 0x9E3779B97F4A7C15;
    static constinit std::atomic<u64> s_State{kStep};
    for (u64 i = 0; i < size; ++i) {
        const u64 x = s_State.fetch_add(kStep, std::memory_order_relaxed) + kStep;
        pOut[i] = static_cast<u8>((x ^ (x >> 29) ^ (x >> 47)) * 0xBF58476D1CE4E5B9 >> 56);
    }
}

}  // namespace nn::os
