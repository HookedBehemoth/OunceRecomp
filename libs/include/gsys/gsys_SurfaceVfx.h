// The effects that draw into the water surface's simulation and into the fluid's grid, seen from above.
#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_View.h"
#include "gsys/gsys_Water.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// WaterSim::flags
enum class WaterSimFlag : u32 {
    None = 0,
    Clear = 1u << 0,   // the textures are cleared first
    SecondSet = 1u << 2,   // other variations of the program (meaning U)
    Pending = 1u << 3,   // to be done at the next chance
    Changed = 7u << 6,   // one of three: the surface was touched
    SkipEffects = 1u << 4,               // for one frame
    HasEffects = 1u << 8,
};
NN_UTIL_ENUM_FLAGS(WaterSimFlag)

/// The water surface's simulation
struct WaterSim {
    /// One view's
    struct View {
        u8 reserved000[8] = {};
        FluidTexturePair<0x80> height;   // +0x008
        u8 reserved210[8] = {};
        FluidTexturePair<0x80> velocity; // +0x218 (the name is a guess)
        u8 reserved420[8] = {};
        ShadowViewSource result;         // +0x428: what the simulation makes of them
        u8 reserved4e8[0x528 - 0x4e8] = {};
        agl::TextureSamplerData heightSampler;     // +0x528: texture samplers
        agl::TextureSamplerData velocitySampler;   // +0x620
        u8 sampler[0xf8] = {};           // +0x718: a texture sampler
        agl::UniformBlock block;         // +0x810
        s32 centerX = 0;                 // +0x898: in units
        s32 centerZ = 0;                 // +0x89c
        u8 reserved8a0[0x18] = {};
    };
    static_assert(NN_OFFSETOF(View, centerX) == 0x898);
    static_assert(sizeof(View) == 0x8b8);

    u8 reserved00[8] = {};
    WaterSimFlag flags = WaterSimFlag::None;  // +0x08
    u8 isOn = 0;               // +0x0c: 1
    u8 reserved0d[3] = {};
    const agl::ShaderProgram* pProgram = nullptr;   // +0x10
    u8 reserved18[8] = {};
    u32 viewCount = 0;         // +0x20
    u8 reserved24[4] = {};
    View* pViews = nullptr;    // +0x28
    u8 reserved30[8] = {};
    agl::UniformBlock blockA;  // +0x38
    u8 reservedc0[0x100 - 0x38 - sizeof(agl::UniformBlock)] = {};
    agl::UniformBlock blockB;  // +0x100
    u8 reserved188[0x1e4 - 0x100 - sizeof(agl::UniformBlock)] = {};
    f32 secondsLeft = 0.0f;    // +0x1e4: the simulation goes on this long; 0: it stands still
    const WaterSurfaceParamHolder* pSettings = nullptr;   // +0x1e8

    View& GetView(u32 slot) { return pViews[slot < viewCount ? slot : 0u]; }
    /// The simulation of one view, if it is to run (water_surface_sim_gate)
    void Update(agl::DrawHolder& holder, RmViewRecord& view);
    /// water_surface_vfx_draw
    void DrawEffects(agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view);

private:
    void Simulate(agl::DrawHolder& holder, RmViewRecord& view);   // pass_water_surface_sim
};
static_assert(NN_OFFSETOF(WaterSim, viewCount) == 0x20);
static_assert(NN_OFFSETOF(WaterSim, pViews) == 0x28);
static_assert(NN_OFFSETOF(WaterSim, pProgram) == 0x10);
static_assert(NN_OFFSETOF(WaterSim, blockA) == 0x38);
static_assert(NN_OFFSETOF(WaterSim, blockB) == 0x100);
static_assert(NN_OFFSETOF(WaterSim, secondsLeft) == 0x1e4);
static_assert(NN_OFFSETOF(WaterSim, pSettings) == 0x1e8);
static_assert(NN_OFFSETOF(WaterSim::View, velocity) == 0x218);
static_assert(NN_OFFSETOF(WaterSim::View, result) == 0x428);
static_assert(NN_OFFSETOF(WaterSim::View, heightSampler) == 0x528);
static_assert(NN_OFFSETOF(WaterSim::View, velocitySampler) == 0x620);
static_assert(NN_OFFSETOF(WaterSim::View, block) == 0x810);
static_assert(NN_OFFSETOF(WaterSim::View, sampler) == 0x718);

/// Into the fluid's fog state (pass_fluid_fog_vfx) and its velocity (pass_fluid_velocity_vfx)
void DrawFluidFogEffects(EnvFluid& fluid, agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view);
void DrawFluidVelocityEffects(EnvFluid& fluid, agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view);
/// Both, and the fluid's noise when it is out of date (pass_fluid_vfx)
void DrawFluidEffects(EnvFluid& fluid, agl::DrawHolder& holder, const RmViewRecord& view);

}  // namespace gsys
