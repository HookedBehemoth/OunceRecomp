#pragma once

#include "nn/types.h"

namespace game {

/// When the frame of game an object was last looked at, and whether it was marked then and the time before (set atomically)
struct ActorFrameStamp {
    u64 bits = 0;   // 0..15 the frame, 32 marked the time before, 33 marked

    /// A frame's first mark stays; a later look that finds it unmarked takes it away
    void Set(u32 frame, bool isMarked);
};

}  // namespace game
