#pragma once

#include "agl/agl_TextureSampling.h"
#include "engine/engine_Boundary.h"

namespace agl {
struct DrawHolder;
}  // namespace agl

namespace agl::env {

/// What a cube filter is run on
struct CubeFilterJob {
    DrawHolder* pHolder = nullptr;
    TextureSamplerData* pTexture = nullptr;   // +0x08: the cube, of which the levels from 1 on are made
    u32 cubeIndex = 0;                        // +0x10: of an array
};
static_assert(NN_OFFSETOF(CubeFilterJob, pTexture) == 0x08);
static_assert(NN_OFFSETOF(CubeFilterJob, cubeIndex) == 0x10);

/// The filter that makes a cube's levels rougher and rougher, from samples around the direction (GGX)
struct CubeFilter {
    /// What a roughness becomes: the object's virtual functions are the game's
    struct GUEST_CLASS(vt_cube_filter_curve) Curve {
        /// The roughness it makes of the level's (+0x0), when it is on (+0x8)
        GUEST_VIRTUAL(0x0) void Apply(f32 roughness, f32* pOut) const;
        GUEST_VIRTUAL(0x8) bool IsOn() const;

        const void* pVirtuals = nullptr;
    };

    const void* pVirtuals = nullptr;
    u32 levelCount = 0x20;         // +0x08: at most so many
    u32 sampleCount = 0x20;        // +0x0c: of a level from 2 on
    u32 firstSampleCount = 0x20;   // +0x10: of level 1
    u32 reserved14 = 0;
    Curve curve;                   // +0x18

    /// Every level from the one before it (pass_cubemap_filter_mips)
    void MakeLevels(const CubeFilterJob& job) const;
    /// Every level from 1 on from GGX samples of the cube around each direction, the roughness the level's share of the
    /// levels (through the curve when it is on); its class's second virtual function (pass_cubemap_filter_b)
    GUEST_REPLACE(pass_cubemap_filter_b) void Blur(const CubeFilterJob& job) const;
};
static_assert(NN_OFFSETOF(CubeFilter, levelCount) == 0x08);
static_assert(NN_OFFSETOF(CubeFilter, sampleCount) == 0x0c);
static_assert(NN_OFFSETOF(CubeFilter, firstSampleCount) == 0x10);
static_assert(NN_OFFSETOF(CubeFilter, curve) == 0x18);

/// The cube's levels from firstLevel to before levelEnd, each from the one before it: CubemapMipmap's variation for the
/// cube's kind, all six faces of a level drawn at once (pass_cubemap_filter)
GUEST_REPLACE(pass_cubemap_filter) void MakeCubeLevels(TextureSamplerData& cube, DrawHolder& holder, u32 cubeIndex, u32 firstLevel,
                                                       u32 levelEnd);

}  // namespace agl::env
