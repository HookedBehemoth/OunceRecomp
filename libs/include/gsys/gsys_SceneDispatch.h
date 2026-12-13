#pragma once

#include "agl/agl_DrawRecord.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// The textures of a view that the scene's small compute pass reads and a pass draws over the picture (its first part)
struct SceneDispatchSource {
    struct View {
        void* pTextureA = nullptr;              // +0x000: a dynamic texture
        void* pTextureD = nullptr;              // +0x008: a dynamic texture
        void* pTextureC = nullptr;              // +0x010: null: samplerD shows nothing
        void* pTextureE = nullptr;              // +0x018: a dynamic texture
        void* pTextureB = nullptr;              // +0x020: a dynamic texture
        agl::TextureSamplerData sampler;        // +0x028: a texture sampler
        agl::TextureSamplerData samplerB;       // +0x120: a texture sampler
        agl::TextureSamplerData samplerC;       // +0x218: a texture sampler
        agl::TextureSamplerData samplerD;       // +0x310: a texture sampler
        agl::TextureSamplerData samplerE;       // +0x408: a texture sampler
        u8 reserved500[0x510 - 0x500] = {};
        agl::RenderBuffer waterBuffer;          // +0x510: the render buffer before and after the water
        agl::TargetData waterTargetA;           // +0x578: its color targets
        agl::TargetData waterTargetD;           // +0x680
        agl::TargetData waterDepthTarget;       // +0x788: its depth target
        agl::RenderBuffer buffer;               // +0x890: the reduced passes' render buffer
        agl::TargetData target;                 // +0x8f8: its color target
        agl::TargetData depthTarget;            // +0xa00: its depth target
        u8 reservedB08[0xb90 - 0xb08] = {};
    };
    struct Program {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
    };
    static_assert(NN_OFFSETOF(View, pTextureB) == 0x20);
    static_assert(NN_OFFSETOF(View, pTextureD) == 0x08);
    static_assert(NN_OFFSETOF(View, pTextureE) == 0x18);
    static_assert(NN_OFFSETOF(View, samplerB) == 0x120);
    static_assert(NN_OFFSETOF(View, samplerE) == 0x408);
    static_assert(NN_OFFSETOF(View, waterBuffer) == 0x510);
    static_assert(NN_OFFSETOF(View, waterTargetA) == 0x578);
    static_assert(NN_OFFSETOF(View, waterDepthTarget) == 0x788);
    static_assert(NN_OFFSETOF(View, buffer) == 0x890);
    static_assert(NN_OFFSETOF(View, target) == 0x8f8);
    static_assert(NN_OFFSETOF(View, depthTarget) == 0xa00);
    static_assert(NN_OFFSETOF(View, samplerC) == 0x218);
    static_assert(NN_OFFSETOF(Program, pVariations) == 0x08);
    static_assert(NN_OFFSETOF(View, sampler) == 0x28);
    static_assert(NN_OFFSETOF(View, buffer) == 0x890);
    static_assert(NN_OFFSETOF(View, target) == 0x8f8);
    static_assert(sizeof(View) == 0xb90);

    u8 reserved00[8] = {};
    u32 viewCount = 0;       // +0x08
    u8 reserved0c[4] = {};
    View* pViews = nullptr;  // +0x10
    u8 isOn = 0;             // +0x18: 1
    u8 hasFluid = 0;         // +0x19: 1: the fluid's fog is drawn
    u8 reserved1a[6] = {};
    const Program* pProgram = nullptr;   // +0x20
    f32 clearColor[4] = {};              // +0x28: of the reduced prepass
    u8 flags = 0;            // +0x38: bit 0: off

    bool IsOn() const { return isOn == 1 && (flags & 1) == 0; }
    View& GetView(u32 view) const { return pViews[view < viewCount ? view : 0u]; }
    /// The fog effects of the small size, into samplerD's texture (pass_reduce_prepass)
    void DrawReducePrepass(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config);
    /// Its textures drawn over the picture, and given back (f_802a7380)
    void Draw(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view) const;
    /// The water's depth, of the whole size (pass_fog_prepass_depth)
    void DrawWaterDepth(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config) const;
    /// The reduced depth's copy, with the water and the models that bend light drawn into it (pass_fog_half_depth)
    void DrawHalfDepth(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config) const;
    /// The effects and the fluid's fog before the water and after it, into samplers A and B's textures (pass_fog_water)
    void DrawWaterFog(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config) const;
    /// The fog effects of the small size, drawn over the picture (pass_fog_type3)
    void DrawReduced(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view) const;
};
static_assert(NN_OFFSETOF(SceneDispatchSource, pProgram) == 0x20);
static_assert(NN_OFFSETOF(SceneDispatchSource, pViews) == 0x10);
static_assert(NN_OFFSETOF(SceneDispatchSource, isOn) == 0x18);
static_assert(NN_OFFSETOF(SceneDispatchSource, hasFluid) == 0x19);
static_assert(NN_OFFSETOF(SceneDispatchSource, clearColor) == 0x28);
static_assert(NN_OFFSETOF(SceneDispatchSource, flags) == 0x38);

struct SceneDispatch {
    struct View {
        agl::ShaderStorageBlock storage;    // +0x000: a storage block
        agl::UniformBlock uniforms;         // +0x090: a uniform block
    };
    static_assert(NN_OFFSETOF(View, uniforms) == 0x90);
    static_assert(sizeof(View) == 0x118);

    struct Program {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
    };
    static_assert(NN_OFFSETOF(Program, pVariations) == 0x08);

    u8 reserved00[8] = {};
    u32 viewCount = 0;                              // +0x08
    u8 reserved0c[4] = {};
    View* pViews = nullptr;                         // +0x10
    const Program* pProgram = nullptr;              // +0x18
    const SceneDispatchSource* pSource = nullptr;   // +0x20: null: the reduced target's texture is read

    /// (pass_scene_dispatch)
    void Dispatch(agl::DrawHolder& holder, const RenderPassConfig& config);
};
static_assert(NN_OFFSETOF(SceneDispatch, pViews) == 0x10);
static_assert(NN_OFFSETOF(SceneDispatch, pSource) == 0x20);

/// Every level and layer the two textures share is copied (pass_copy_target)
GUEST_REPLACE(pass_copy_target) void CopyTexture(const agl::TextureData& from, agl::DrawHolder& holder, const agl::TextureData& to);

/// One layer of a level of the first copied into the second's (texture_level_copy)
GUEST_REPLACE(texture_level_copy) void CopyTextureLevel(const agl::TextureData& from, agl::DrawHolder& holder, const agl::TextureData& to,
                                                        u32 layer, u32 level);

/// A layer of a level of the first copied into a layer of a level of the second (texture_level_copy_to)
GUEST_REPLACE(texture_level_copy_to) void CopyTextureLevelTo(const agl::TextureData& from, agl::DrawHolder& holder, const agl::TextureData& to,
                                                             u32 toLayer, u32 toLevel, u32 fromLayer, u32 fromLevel);

/// One level and layer of both, with a barrier before and after the copy (0: none)
void CopyTexture(agl::DrawHolder& holder, const agl::TextureData& from, const agl::TextureData& to, u32 level, u32 layer,
                 u32 barrierBits = 0);

}  // namespace gsys
