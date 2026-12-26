// What the game steps by a count or a clock of its own, held while the world stands still, or while it waits for a scenario's early freeze
// (ounce_WorldFreeze.h; DEVIATION(world-freeze)). Its two frame steps are 0 then by themselves (frame_time.cpp, agl::DisplayFrame::RunFrame)
#include "ounce/ounce_WorldFreeze.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "hos.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "patches.h"

namespace {

ounce::WorldFreeze& Freeze() { return ounce::GetWorldFreeze(); }

/// The cameras' views (matrix, eye, target and up) as they were first handed over in the freeze: the camera eases towards Link by a share a
/// frame, and the eye still moved 0.017 in the 1700 frames after one
class HeldViews {
public:
    void Hold(uint64_t view) {
        const host::ScopedLock lock(m_Mutex);
        const bool isFrozen = Freeze().IsFrozen();
        if (isFrozen != m_WasFrozen) std::ranges::fill(m_Views, View{}), m_WasFrozen = isFrozen;
        if (!isFrozen) return;
        View* pView = std::ranges::find(m_Views, view, &View::view);
        void* const pBytes = &At<uint8_t>(view + kStart);
        if (pView != std::end(m_Views)) {
            std::memcpy(pBytes, pView->bytes, sizeof(pView->bytes));
        } else if (pView = std::ranges::find(m_Views, uint64_t{0}, &View::view); pView != std::end(m_Views)) {
            pView->view = view;
            std::memcpy(pView->bytes, pBytes, sizeof(pView->bytes));
        }
    }

private:
    static constexpr size_t kStart = 0x10, kEnd = 0x90;
    struct View {
        uint64_t view;
        uint8_t bytes[kEnd - kStart];
    };

    host::Mutex m_Mutex;
    View m_Views[8]{};
    bool m_WasFrozen = false;
};
constinit HeldViews s_Views;

/// What the game's pauses hold (the module's +0x480): a bit for each group of what steps, and a table from the hash of a group's name to its bit
struct HoldNames {
    const uint32_t* pNames;   // (open addressing; 0: free)
    const uint8_t* pBits;
    uint32_t count, size;
};
struct HoldSet {
    uint32_t bits[4];
    const HoldNames* pNames;
};

void HoldPhysics(HoldSet& set) {
    constexpr uint32_t kPhysics = 0x51897502;
    const HoldNames* const pNames = set.pNames;
    if (!Freeze().IsFrozen() || pNames == nullptr || pNames->pNames == nullptr || pNames->pBits == nullptr) return;
    for (uint32_t n = 0; n < pNames->size; ++n) {
        const uint32_t at = (kPhysics % pNames->size + n) % pNames->size;
        if (pNames->pNames[at] == 0) return;
        if (pNames->pNames[at] != kPhysics) continue;
        const uint8_t bit = pNames->pBits[at];
        set.bits[bit >> 5] |= 1u << (bit & 31);
        return;
    }
}

}  // namespace

// ---- the scene's clocks: the system task's step (the model scene's, the environment's wind, fog and caustics), the effects' groups' steps
// (vfx_step_write) and the terrain's time, which is taken back by the step that is about to be added (whole frames: exact)

PATCH_AT(0x80528c34, word(0xbd400420), after, s0, freeze_task_step, as(s0, step)) { return Freeze().StopsClocks() ? 0.0f : step; }
PATCH_AT(0x82beeaac, word(0xbd142501), before, s1, freeze_vfx_step_1, as(s1, step)) { return Freeze().HoldsClocks() ? 0.0f : step; }
PATCH_AT(0x82beeabc, word(0x1e201c49), after, s9, freeze_vfx_step, as(s9, step)) { return Freeze().HoldsClocks() ? 0.0f : step; }
PATCH_AT(0x805241c0, word(0xfd449661), before, none, freeze_terrain_time, as(x19, system), as(s8, step)) {
    if (Freeze().HoldsClocks()) At<double>(system + 0x928) -= step;
}
// The timer of the pre-actor display set (docs/graphics/pre-actor.md): at 0 the instance records go into the other of two buffers, whose shapes
// have serials of their own, so the frame drawn changed every 301 presents
PATCH_AT(0x8036c8b0, word(0x1e202008), before, s0, freeze_preactor_timer, as(s0, timer), as(x19, state)) {
    return Freeze().StopsClocks() ? At<float>(state + 0xd0) : timer;
}

// ---- the world manager (wm_mgr_update: the time of day, the palette, the wind)

PATCH_FUNC(0x803ec480, word(0xd503237f), body(0x5f5c50eef44f424a), aapcs, none, freeze_world, orig, as(x0, world), as(x1, frame)) {
    if (Freeze().TakeWorldReset()) {
        const uint32_t& seconds = At<uint32_t>(At<uint64_t>(world + 0x510) + 0x28);
        const uint32_t before = seconds;
        Freeze().SetResetting(true);
        guest_orig(orig, world, frame);
        Freeze().SetResetting(false);
        host::Log("freeze early: the WorldMgr's one update, a reset: time of day %u s (%u before), EV %.6f", seconds, before,
                  static_cast<double>(At<float>(At<uint64_t>(world + 0x578) + 0x10 + 0x6b4)));
    } else if (!Freeze().HoldsWorld()) {
        guest_orig(orig, world, frame);
    }
}
// (the scale of the frame's step in it: no time passes in the reset)
PATCH_AT(0x803ecd38, word(0xbd776a61), after, s1, freeze_world_step, as(s1, scale)) { return Freeze().IsResetting() ? 0.0f : scale; }
// (the environment's input: a reset, as a load asks for, that jumps to the lights, and two minutes of frames, past the slowest palette. It eases
// towards its targets by a share of the frames, so without them it kept what ran before)
PATCH_AT(0x803ce170, word(0xa94026a8), before, none, freeze_world_reset, as(x21, input)) {
    if (!Freeze().IsResetting()) return;
    At<uint8_t>(input) = 1, At<uint8_t>(input + 0x1c) = 1;
    At<float>(input + 0x20) = 3600.0f;
}
// (the eye's adaptation as the exposure reads it: scene_env_value_adjusted)
PATCH_AT(0x803d9580, word(0xbd432d01), after, s1, freeze_exposure_a, as(s1, average)) { return Freeze().GetAverage(0, average); }
PATCH_AT(0x803d9590, word(0xbd434d03), after, s3, freeze_exposure_b, as(s3, average)) { return Freeze().GetAverage(1, average); }

// ---- the cameras

PATCH_AT(0x804e506c, word(0xb4005868), before, none, freeze_view, as(x20, view)) { s_Views.Hold(view); }
// (the player's divides by the step, its input's +8: its speeds became NaN, and the main view, which takes no NaN over, stood still for the rest of
// the run. The frame after a freeze has that step too)
PATCH_FUNC(0x80644c80, word(0xd503237f), body(0x7c1faf359af54b78), aapcs, none, freeze_player_camera, orig, as(x0, camera), as(x1, input)) {
    if (At<float>(input + 8) != 0.0f) guest_orig(orig, camera, input);
}

// ---- the physics (module_calc), held as the game's own pauses hold it. A step of 0 is no pause to Havok: the worlds went on with 1 / step = inf,
// and the first step after the freeze crashed in the contact solver. The set is made anew after it was handed over, so the bit is set where it is made
// and where it is used

PATCH_AT(0x80706de0, word(0x91120261), before, none, freeze_physics, as(x19, module)) { HoldPhysics(At<HoldSet>(module + 0x480)); }
PATCH_AT_SITE(0x80707100, word(0x91120261), before, none, freeze_physics, as(x19, module));
PATCH_AT_SITE(0x807070c4, word(0xb9048e6b), after, none, freeze_physics, as(x19, module));
PATCH_AT_SITE(0x80707350, word(0xb9048e6b), after, none, freeze_physics, as(x19, module));

// ---- what a frame takes from the one before: the count of frames that the plants sway by, and a shadow block that the game uploads with bytes of its
// stack that it never wrote

PATCH_AT(0x805879d4, word(0xaa0203e1), before, none, freeze_foliage, as(x0, context)) {
    static bool s_IsHeld;
    static uint32_t s_Count;
    uint32_t& count = At<uint32_t>(context + 0x2a40);   // (gsys::FoliageCullContext::frameCount)
    if (!Freeze().IsFrozen()) {
        s_IsHeld = false;
    } else if (!s_IsHeld) {
        s_Count = count, s_IsHeld = true;
    } else {
        count = s_Count;
    }
}
PATCH_AT(0x80425980, word(0xb0024428), before, none, freeze_shadow_block, sp) {
    if (Freeze().IsFrozen()) std::memset(&At<uint8_t>(sp + 0x88), 0, 0x4b0);
}
