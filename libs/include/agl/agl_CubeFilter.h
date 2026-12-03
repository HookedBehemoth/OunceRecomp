#pragma once

#include "agl/agl_TextureSampling.h"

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
    struct Curve {
        const void* pVirtuals = nullptr;
    };

    const void* pVirtuals = nullptr;
    u32 levelCount = 0x20;         // +0x08: at most so many
    u32 sampleCount = 0x20;        // +0x0c: of a level from 2 on
    u32 firstSampleCount = 0x20;   // +0x10: of level 1
    u32 unk14 = 0;
    Curve curve;                   // +0x18

    /// Every level from the one before it (pass_cubemap_filter_mips)
    void MakeLevels(const CubeFilterJob& job) const;
    /// Every level from the samples (pass_cubemap_filter_b)
    void Blur(const CubeFilterJob& job) const;
};
static_assert(NN_OFFSETOF(CubeFilter, levelCount) == 0x08);
static_assert(NN_OFFSETOF(CubeFilter, sampleCount) == 0x0c);
static_assert(NN_OFFSETOF(CubeFilter, firstSampleCount) == 0x10);
static_assert(NN_OFFSETOF(CubeFilter, curve) == 0x18);

/// The cube's levels from firstLevel on, each from the one before it (pass_cubemap_filter)
void MakeCubeLevels(DrawHolder& holder, TextureSamplerData& cube, u32 cubeIndex, u32 firstLevel, u32 levelEnd);

}  // namespace agl::env
