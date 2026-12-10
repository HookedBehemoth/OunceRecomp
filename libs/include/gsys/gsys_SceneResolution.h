#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// What the scene's update before its pictures (gsys_SceneResolution.cpp) asks of the engine's objects

namespace gsys {

/// A demo's sequence (an engine class)
struct GUEST_CLASS(vt_demo_sequence, vt_demo_sequence_a) DemoSequence {
    static constexpr s32 State_Ending = 3;

    const void* pVtable = nullptr;
    u8 reserved08[0x24] = {};
    s32 state = 0;                     // +0x2c

    /// Whether the demo ends (the game tests the state itself when the class's is the slot's)
    GUEST_VIRTUAL_DEFAULT(0x40, seq_demo_is_ending, IsEndingOwn) bool IsEnding() const;
    /// The class's own: seq_demo_is_ending
    bool IsEndingOwn() const { return state == State_Ending; }
};
static_assert(NN_OFFSETOF(DemoSequence, state) == 0x2c);

}  // namespace gsys
