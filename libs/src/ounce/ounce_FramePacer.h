#pragma once

#include <cstdint>

#include "host/host_Mutex.h"

namespace ounce {

/// The frame_rate setting (30|60|120|vsync) in frames a second; vsync: the display's refresh rate, 60 when that is not known (0)
int GetFrameRateCap(int choice, int displayMhz);
/// The rate that frames are held to: the cap, or the display's when it refreshes slower
int GetPaceRate(int cap, int displayMhz);

/// The window's textures as the console's display queue has them: each present is shown at its display time, the later of the
/// present and one period after the frame shown before it, and a texture is free again once the frame presented after it is
/// shown. With three textures (OoT) a frame slower than the display waits for nothing and a fast one is held to the display's
/// rate, two frames queued at most. Waiting one period after the last present instead would hold every frame over 16.7 ms to
/// the next vsync step
class FramePacer {
public:
    /// When the texture of the frame that is drawn next is free, with `activeCount` textures by turns; 0: it is
    int64_t GetTextureFreeNs(int activeCount);
    /// isHeld false: the frame did not wait for its texture and is shown as it comes, so that a run of them leaves no queue
    /// to wait out
    void Present(int64_t nowNs, int64_t periodNs, bool isHeld);

private:
    static constexpr int kKept = 16;

    host::Mutex m_Mutex;   ///< (one thread draws, another presents)
    int64_t m_ShownAt[kKept]{};
    int64_t m_ShownCount = 0;
    int64_t m_NextFrameNs = 0;
};

}  // namespace ounce
