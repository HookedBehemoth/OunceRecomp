#pragma once

#include "nn/os/os_MessageQueue.h"

namespace ounce {

/// A message waited for and taken from a sead thread's queue, as nn::os::ReceiveLightMessageQueue: the thread is idle
/// from its queue's end to the next message, which HoldForLoads needs to know exactly
u64 ReceiveThreadMessage(nn::os::LightMessageQueueType& queue);

/// Test-only (debug.hold_loads, with stop_at and input.fixed_step; DEVIATION(load-hold)): the game's loader threads take
/// work only here and are waited for: the main thread calls it at the frame's end, before the next frame's game logic
/// starts. So what a frame's logic asks for is there for the next frame's, whatever the PC's speed, and a load takes the
/// same frames in every run; the game's clocks stand still meanwhile. Logic that waits for a load in the middle of its
/// frame gets it: once all its threads sleep, the loaders run. A loader that works on for a minute ends the run with an
/// error that names it
void HoldForLoads();

namespace detail {
extern bool g_AreLoadersRunMidFrame;   // (atomic: read and written with __atomic)
void WaitForMidFrameLoaders();
}  // namespace detail

/// A thread has woken from a wait of nn::os. While the loaders run in the middle of a frame, a thread of the logic goes
/// on only when they are done: it was woken by the first load that it waited for, and would see as much of the others'
/// as they got done meanwhile
inline void OnThreadWoken() {
    if (__atomic_load_n(&detail::g_AreLoadersRunMidFrame, __ATOMIC_ACQUIRE)) detail::WaitForMidFrameLoaders();
}

/// The main thread waits for the present, the GPU or the display, as long as it lives: that wait ends without a load, so
/// it does not count as logic that waits for one
class FrameWait {
public:
    FrameWait();
    ~FrameWait();
    FrameWait(const FrameWait&) = delete;
    FrameWait& operator=(const FrameWait&) = delete;
};

/// The same for a loader that works in rounds, one after another, until later frames have made what it looks for: in a test
/// run it gets a fixed number of rounds a frame, while the frame is held. Before a round
void WaitForRound();
/// It has nothing to do this frame, where the game sleeps for a frame's time: no more rounds until the next (false: no
/// test run, the game's sleep is to be made)
bool EndRounds();
/// The same for a loader that looks for work, takes all there is and then sleeps for a time: in a test run it looks again
/// as the held frame's loaders have come to rest, until its looks give them nothing more to do (false: no test run, the
/// game's sleep is to be made)
bool WaitForLook();

}  // namespace ounce
