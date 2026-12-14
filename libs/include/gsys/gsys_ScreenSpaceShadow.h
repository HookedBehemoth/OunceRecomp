#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"

// The screen-space shadow: a compute pass that marches the scene depth towards the main light's place on the screen.
// Offsets are the engine's; spans nobody reads are reserved.

namespace gsys {

/// The pass's context block (member 0 of contextBlock): the view and the march's parameters (screen_space_shadow's
/// cCommon; from +0x30 the names of its reflection)
struct ScreenSpaceShadowContext {
    nn::util::Float3 lightDirection = {};   // +0x00: the light in the view, x and y scaled by the projection
    f32 nearZ = 0.0f;                       // +0x0c
    nn::util::Float2 projectionOffset = {}; // +0x10
    f32 nearOverRange = 0.0f;               // +0x18: near / (far - near)
    f32 oneMinusNearOverFar = 0.0f;         // +0x1c
    f32 range = 0.0f;                       // +0x20: far - near
    f32 invRange = 0.0f;                    // +0x24
    f32 projection22 = 0.0f;                // +0x28
    f32 projection23 = 0.0f;                // +0x2c
    u32 stepCount = 0;                      // +0x30
    f32 nearDepth = 0.0f;                   // +0x34: the depth buffer's value at nearDistance
    f32 farDepth = 0.0f;                    // +0x38: and at farDistance
    f32 bias = 0.0f;                        // +0x3c: cBias
    f32 thickness = 0.0f;                   // +0x40: cThickness
};
static_assert(sizeof(ScreenSpaceShadowContext) == 0x44);

/// The dispatch's size block: the image's size and the light on it
struct ScreenSpaceShadowSize {
    u32 width = 0, height = 0;              // +0x00
    nn::util::Float2 invSize = {};          // +0x08
    nn::util::Float2 lightPixel = {};       // +0x10
    f32 lightDepth = 0.0f;                  // +0x18
    f32 lightSign = 0.0f;                   // +0x1c
    f32 stepLength = 0.0f;                  // +0x20: in pixels
};
static_assert(sizeof(ScreenSpaceShadowSize) == 0x24);

/// ScreenSpaceShadow::flags
enum class ScreenSpaceShadowFlag : u8 {
    None = 0,
    Enabled = 1u << 0,   // the scene's shadow setting isEnableScreenSpaceShadow
};
NN_UTIL_ENUM_FLAGS(ScreenSpaceShadowFlag)

struct ScreenSpaceShadow {
    u8 reserved000[8] = {};
    const agl::ShaderProgram* pProgram = nullptr;   // +0x008
    void* pTexture = nullptr;               // +0x010: a dynamic texture
    agl::TextureSamplerData sampler;        // +0x018: of it
    agl::RenderBuffer buffer;               // +0x110
    agl::TargetData target;                 // +0x178: of the buffer
    agl::UniformBlock contextBlock;         // +0x280
    nn::util::Float2 lightScreen = {};      // +0x308: the light's place, 0 .. 1 on the screen
    f32 lightDepth = 0.0f;                  // +0x310: its depth, 0 .. 1
    f32 lightSign = 0.0f;                   // +0x314: 1: in front, -1: behind
    ScreenSpaceShadowFlag flags = ScreenSpaceShadowFlag::None;   // +0x318
    u8 reserved319[3] = {};
    f32 rayLength = 0.0f;                   // +0x31c: in screen heights
    u32 stepCount = 0;                      // +0x320
    f32 thickness = 0.0f;                   // +0x324: the context's
    f32 bias = 0.0f;                        // +0x328: the context's
    f32 nearDistance = 0.0f;                // +0x32c: no shadow nearer than it
    f32 farDistance = 0.0f;                 // +0x330: nor beyond it

    /// Writes the view's context block (its other copy becomes the current one) and the light's place on the screen.
    /// `lightDirection` is the way the light travels.
    GUEST_REPLACE(screen_space_shadow_view_update) void UpdateView(const nn::util::Float3& lightDirection, const sead::Frustum& camera);
    /// The frame's texture of the shadow, on the sampler and the buffer (pass_screen_space_shadow)
    void AllocateTexture(agl::DrawHolder& holder, u32 width, u32 height);
    /// Writes it from a depth texture (screen_space_shadow_dispatch)
    void Dispatch(agl::DrawHolder& holder, void* pDepth);
    /// The size block for an image of width x height.
    ScreenSpaceShadowSize GetSizeBlock(u32 width, u32 height) const;

private:
    void WriteContext(const nn::util::Float3& lightDirection, const sead::Frustum& camera);
    void UpdateLightScreen(const nn::util::Float3& lightDirection, const sead::Frustum& camera);
};
static_assert(NN_OFFSETOF(ScreenSpaceShadow, buffer) == 0x110);
static_assert(NN_OFFSETOF(ScreenSpaceShadow, target) == 0x178);
static_assert(NN_OFFSETOF(ScreenSpaceShadow, contextBlock) == 0x280);
static_assert(NN_OFFSETOF(ScreenSpaceShadow, lightScreen) == 0x308);
static_assert(NN_OFFSETOF(ScreenSpaceShadow, flags) == 0x318);
static_assert(NN_OFFSETOF(ScreenSpaceShadow, farDistance) == 0x330);

}  // namespace gsys
