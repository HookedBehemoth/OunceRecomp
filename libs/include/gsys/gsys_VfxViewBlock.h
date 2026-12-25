#pragma once

#include "gsys/gsys_Env.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// The words the vfx shaders read for a view (a block of VfxGsysState::pViewBlocks). Each "not set" case leaves the
/// engine's stack bytes in the block; here the words are 0. The shaders (the effect files' BNSHs) declare it as
/// NnVfx3CustomShaderConstantBuffer3, at the custom slot the system binds it to (BlockSlot::View); their reflection
/// names blocks but not members, and no agl archive declares it, so the names here are from the writer.
struct VfxViewBlock {
    nn::util::Float4 lightDirection{};                    // +0x000: not set without a light set
    nn::util::Float3 centre{};                            // +0x010
    f32 horizontalSpeed = 0.0f;                           // +0x01c
    nn::util::Float3 velocity{};                          // +0x020
    f32 speed = 0.0f;                                     // +0x02c
    nn::util::Float3 unk30{};                             // +0x030
    f32 reserved3c = 0.0f;                                // +0x03c
    nn::util::Float4 lightColor{0.0f, 0.0f, 0.0f, 1.0f};  // +0x040
    nn::util::Float4 unk50{0.0f, 0.0f, 0.0f, 1.0f};       // +0x050: the light set's unk10
    nn::util::Float2 unk60{};                             // +0x060: not set without a light set
    f32 reserved68[2] = {};                               // +0x068: never set
    f32 shadowScale = 0.0f;                               // +0x070: these four not set without a light set
    f32 shadowOffset = 0.0f;                              // +0x074
    f32 unk78 = 0.0f;                                     // +0x078
    f32 unk7c = 0.0f;                                     // +0x07c
    nn::util::MatrixRowMajor4x4f unk80{};                 // +0x080
    nn::util::MatrixRowMajor4x4f previousViewProjection{};  // +0x0c0
    /// The projection times the view at the previous camera position (the matrix above after a jump)
    nn::util::MatrixRowMajor4x4f translatedViewProjection{};  // +0x100
    nn::util::Float4 windB{};                             // +0x140: the wind direction by VfxGsysState +0x470
    nn::util::Float4 wind{};                              // +0x150: the wind direction by its speed
    nn::util::Float4 heightMapParam0{};                   // +0x160: not set without a stage, as param1
    nn::util::Float4 heightMapParam1{};                   // +0x170
    nn::util::Float4 nearestPoint{0.0f, 0.0f, 0.0f, 1.0f};        // +0x180
    nn::util::Float4 secondNearestPoint{0.0f, 0.0f, 0.0f, 1.0f};  // +0x190
    f32 unk1a0 = 0.0f;                                    // +0x1a0
    f32 stageScale = 0.0f;                                // +0x1a4: not set without a height map
    f32 reserved1a8[2] = {};                              // +0x1a8: never set
    nn::util::Float4 unk1b0[2] = {};                      // +0x1b0: the vfx manager's
};
static_assert(NN_OFFSETOF(VfxViewBlock, velocity) == 0x020);
static_assert(NN_OFFSETOF(VfxViewBlock, lightColor) == 0x040);
static_assert(NN_OFFSETOF(VfxViewBlock, shadowScale) == 0x070);
static_assert(NN_OFFSETOF(VfxViewBlock, previousViewProjection) == 0x0c0);
static_assert(NN_OFFSETOF(VfxViewBlock, windB) == 0x140);
static_assert(NN_OFFSETOF(VfxViewBlock, heightMapParam0) == 0x160);
static_assert(NN_OFFSETOF(VfxViewBlock, nearestPoint) == 0x180);
static_assert(NN_OFFSETOF(VfxViewBlock, unk1b0) == 0x1b0);
static_assert(sizeof(VfxViewBlock) == 0x1d0);

}  // namespace gsys
