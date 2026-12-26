// What the game steps by a count or a clock of its own, held while the world stands still, or while it waits for a scenario's early freeze
// (ounce_WorldFreeze.h; DEVIATION(world-freeze)). Its two frame steps are 0 then by themselves (frame_time.cpp, agl::DisplayFrame::RunFrame)
#include "ounce/ounce_WorldFreeze.h"

#include <cstring>

#include "engine/engine_HoldSet.h"
#include "hos.h"
#include "patches.h"

namespace {

ounce::WorldFreeze& Freeze() { return ounce::GetWorldFreeze(); }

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

// ---- the physics (module_calc), held as the game's own pauses hold it. A step of 0 is no pause to Havok: the worlds went on with 1 / step = inf,
// and the first step after the freeze crashed in the contact solver. The set is made anew after it was handed over, so the bit is set where it is made
// and where it is used

PATCH_AT(0x80706de0, word(0x91120261), before, none, freeze_physics, as(x19, module)) {
    if (Freeze().IsFrozen()) At<engine::HoldSet>(module + 0x480).Hold(engine::HoldGroup::Physics);
}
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
