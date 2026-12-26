#pragma once

#include "host/host_Mutex.h"
#include "nn/os/os_Atomic.h"
#include "nn/types.h"

namespace agl {
struct DisplayFrame;
struct FrameRateController;
}  // namespace agl

namespace ounce {

/// The game's time follows the clock. The engine steps a frame by 60 / <its rate, whole frames a second> 60ths, and holds the rate
/// at 60, 30 or 20: at 52 fps the game ran at 83% of its speed. Each present gives it the rate of the last five frames' mean time.
/// A frame steps 1/15 s at most, as on the console, where a slower frame slows the game down.
///
/// Its controller takes no rate above 60, so with a cap above that a frame's own seconds take the rate's place in both of the
/// engine's steps (both or neither: the game's two clocks run on them)
class FrameTime {
public:
    struct Pace {
        int cap;     ///< frames a second, the Frame Rate setting's
        int fixed;   ///< each frame steps 1 / fixed s, whatever it takes (a benchmark, an input recording); 0: the clock's time
    };

    void OnPresent(s64 nowNs, const Pace& pace, agl::FrameRateController& controller);
    /// The frame's seconds; 0: the engine steps by its rate
    f32 GetSeconds() const { return m_Seconds.load(nn::os::MemoryOrder_Relaxed); }
    /// A step that the engine makes as base / rate, the quotient
    f32 Step(f32 base, f32 quotient) const {
        const f32 seconds = GetSeconds();
        return seconds != 0.0f ? base * seconds : quotient;
    }

    /// The whole rate nearest to a frame of so many 60ths, 15 to `most`. What it leaves out goes to the next frame, so that no time
    /// is lost: four 60ths of it at most, or frames that come unpaced would be paid back for long after
    static s32 GetRate(f64 sixtieths, s32 most, f64* pCarry);
    /// What the frame limiter and the display get for a rate that the game asks for, 60 at most: above 60 the frames' own pace
    static constexpr s32 GetLimit(s32 asked, int pace) { return pace > 60 && asked < pace ? pace : asked; }

private:
    static constexpr u32 kSamples = 5;

    f64 m_Samples[kSamples]{};
    f64 m_Carry = 0;
    s64 m_LastNs = 0;
    u32 m_SampleCount = 0, m_NextSample = 0;
    bool m_IsOtherRateLogged = false;
    nn::os::Atomic<f32> m_Seconds{0};   ///< (the game's threads read it)
};
FrameTime& GetFrameTime();

/// How many frames of a 60th an update of a movie player counts. A cutscene places its narration by that count, and the movie itself
/// follows the clock: with a count of one an update the narration ran ahead above 60 fps. Each player keeps what is left of a
/// frame for its next update
class MovieFrames {
public:
    /// A player by its address
    u32 Take(u64 player, f32 seconds);

private:
    struct Carry {
        u64 player;
        u64 lastUse;
        f64 part;
    };
    static constexpr int kCarries = 16;

    host::Mutex m_Mutex;
    Carry m_Carries[kCarries]{};
    u64 m_Uses = 0;
    u32 m_Made = 0;
};
/// The same by the frame that the game is in
u32 TakeMovieFrames(u64 player);

/// Each present
void UpdateFrameTime(s64 nowNs, const FrameTime::Pace& pace);
/// The rate that frames are held to (ounce_Presents.cpp)
int GetPace();
/// The engine's frame, whose rate it is, as each frame's end tells it
void SetDisplayFrame(agl::DisplayFrame& frame);

/// The game's clock in 60ths of a second; 0: it does not run yet
f64 GetGameClock();
void SetGameClock(const f64* pClock);

}  // namespace ounce
