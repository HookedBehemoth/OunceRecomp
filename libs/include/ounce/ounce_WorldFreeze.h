#pragma once

#include "nn/os/os_Atomic.h"
#include "nn/types.h"

namespace ounce {

/// The world stands still, for tests (a scenario's freeze; DEVIATION(world-freeze)): the game's logic runs each frame and advances
/// nothing, and the actors still hand over their models. Two runs of a scene then draw the same frame, whatever their loads took.
///
/// An early freeze comes a fixed count of Link's updates after a map's load. Whatever would follow the load's length is held from
/// the run's start: the clocks of the engine's scene until the last frames before the freeze, and the world manager until some
/// frames after it, when it updates once, as a reset in which no time passes, so that the time of day, the palette and the exposure
/// are what the save and the scene give.
///
/// All of it is taken at a frame's start, so that a frame's steps agree whenever the scenario asks, which is amid one
class WorldFreeze {
public:
    static constexpr int kUsualUpdates = 10;   ///< (the event of the player's arrival starts 4 or 5 updates into play. Frozen, it would never end)
    static constexpr int kClockFrames = 4;     ///< the frames before an early freeze that the clocks run

    /// From the next frame on
    void Ask(bool isFrozen);
    /// After so many of Link's updates in play in a row, kClockFrames or more, after a map's load: the next, or the last when
    /// Link's update now is the first after it
    void AskEarly(int updates, bool isFirstInPlay);
    /// Each update of Link. True: an early freeze counts his updates from this one
    bool OnPlayerUpdate(bool isInPlay);

    void StartFrame();

    bool IsFrozen() const { return m_IsFrozen.load(nn::os::MemoryOrder_Relaxed); }
    /// The frames it stands still, this one counted; -1: it moves
    int GetFrames() const { return IsFrozen() ? m_Frames.load(nn::os::MemoryOrder_Relaxed) : -1; }
    /// The scene's clocks stand still for an early freeze to come. (While frozen, they do by the steps)
    bool HoldsClocks() const { return m_HoldsClocks.load(nn::os::MemoryOrder_Relaxed); }
    bool StopsClocks() const { return IsFrozen() || HoldsClocks(); }
    /// The world manager does not update, but once: when that is asked, the caller says when it runs
    bool HoldsWorld() const { return m_HoldsWorld.load(nn::os::MemoryOrder_Relaxed); }
    bool TakeWorldReset() { return m_IsResetAsked.exchange(false); }
    void SetResetting(bool isResetting) { m_IsResetting.store(isResetting); }
    bool IsResetting() const { return m_IsResetting.load(); }

    /// One of the engine's two steps of the frame: none while frozen, else by the frame's time (FrameTime)
    f32 Step(f32 base, f32 quotient) const;
    /// One of the two averages of the eye's adaptation, as the exposure reads it. They follow the light of every frame since the
    /// run's start. Held, they are 1, as without a reading, or what debug.freeze_exposure gives
    f32 GetAverage(int which, f32 average);

private:
    enum class Early { None, WaitsForPlay, CountsUpdates, CountsFrames };
    static constexpr int kResetFrames = 30;   ///< (past the 15 frames that the shading analyzer's mean is of, and their readback)

    /// An early freeze is still to come
    bool IsPending() const;

    nn::os::Atomic<bool> m_IsAsked{false};
    nn::os::Atomic<bool> m_IsFrozen{false}, m_HoldsClocks{false}, m_HoldsWorld{false}, m_IsResetAsked{false}, m_IsResetting{false};
    nn::os::Atomic<int> m_Frames{0};
    int m_ResetIn = 0;
    nn::os::Atomic<Early> m_Early{Early::None};
    nn::os::Atomic<bool> m_IsEarlyTaken{false};
    nn::os::Atomic<int> m_EarlyFrames{0};
    int m_EarlyUpdates = 0, m_UpdatesLeft = 0;   // (Link's updates')
    bool m_WasInPlay = false;
    nn::os::Atomic<bool> m_IsAverageLogged[2]{};
};
WorldFreeze& GetWorldFreeze();

}  // namespace ounce
