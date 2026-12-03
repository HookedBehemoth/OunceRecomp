// The effects that draw into the water surface's simulation and into the fluid's grid, seen from above.
#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_View.h"

namespace gsys {

/// The water surface's simulation
struct WaterSim {
    static constexpr u32 Flag_SkipEffects = 1u << 4;   // for one frame
    static constexpr u32 Flag_HasEffects = 1u << 8;

    /// One view's
    struct View {
        u8 reserved000[8] = {};
        FluidTexturePair<0x80> height;   // +0x008
        u8 reserved210[0x688] = {};
        s32 centerX = 0;                 // +0x898: in units
        s32 centerZ = 0;                 // +0x89c
        u8 reserved8a0[0x18] = {};
    };
    static_assert(NN_OFFSETOF(View, centerX) == 0x898);
    static_assert(sizeof(View) == 0x8b8);

    u8 reserved00[8] = {};
    u32 flags = 0;             // +0x08: Flag_*
    u8 reserved0c[0x14] = {};
    u32 viewCount = 0;         // +0x20
    u8 reserved24[4] = {};
    View* pViews = nullptr;    // +0x28

    View& GetView(u32 slot) { return pViews[slot < viewCount ? slot : 0u]; }
    /// water_surface_vfx_draw
    void DrawEffects(agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view);
};
static_assert(NN_OFFSETOF(WaterSim, viewCount) == 0x20);
static_assert(NN_OFFSETOF(WaterSim, pViews) == 0x28);

/// Into the fluid's fog state (pass_sky_a) and its velocity (pass_sky_b)
void DrawFluidFogEffects(EnvFluid& fluid, agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view);
void DrawFluidVelocityEffects(EnvFluid& fluid, agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view);

}  // namespace gsys
