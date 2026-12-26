#pragma once

#include "host/host_Mutex.h"
#include "nn/types.h"

namespace ounce {

/// Whole frames out of a frame step, for the game's counters that add the step, or the step times a whole number, cut to whole frames. At
/// 60 fps the step is 1; at 144 fps it is 0.42, and such a counter never moved. Each counter keeps what is left over. A scene's water
/// surfaces are a counter each every frame: with fewer places than counters they would evict each other in turn and stand still
class WholeFrameCounts {
public:
    /// The counter by its address. carries: false: cut as the game cuts it
    u32 Take(u64 counter, f32 frames, bool carries);

private:
    struct Rest {
        u64 counter;
        u32 lastUse;
        f32 rest;
    };
    static constexpr int kPlaces = 64;

    host::Mutex m_Mutex;
    Rest m_Rests[kPlaces]{};
    u32 m_Uses = 0;
};

/// The same by the frame that the game is in: carried while its own time is the step (ounce_FrameTime.h)
u32 WholeFrames(const void* pCounter, f32 frames);

}  // namespace ounce
