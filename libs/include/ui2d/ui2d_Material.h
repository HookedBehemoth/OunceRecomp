#pragma once

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "ui2d/ui2d_Resources.h"

namespace ui2d {

class DrawState;
struct ConstantsRef;
struct Effects;

struct MaterialExtension {
    enum Kind : s32 { Kind_Effects = 1, Kind_ColorTable = 3 };

    MaterialExtension* pPrev = nullptr;
    MaterialExtension* pNext = nullptr;
    void* pValue = nullptr;        // +0x10
    const void* pOwner = nullptr;  // +0x18
    s32 kind = 0;                  // +0x20
};

/// A texture of a material
struct TextureMap {
    const void* pTexture = nullptr;       // +0x00
    u8 reserved08[0x40] = {};
    nn::gfx::DescriptorSlot slot;         // +0x48
};
static_assert(sizeof(TextureMap) == 0x50);

struct Material {
    static constexpr u32 Flag_ClearsFromFramebuffer = 1u << 0;   // a capture begins with what is behind it
    static constexpr u32 Flag_Drawn = 1u << 3;
    static constexpr u32 Flag_HasEffects = 1u << 13;
    static constexpr u32 Flag_HasProgram = 1u << 14;
    static constexpr s32 RasterizerShift = 5;
    static constexpr u32 RasterizerMask = 3;
    static constexpr s32 TextureCountShift = 15;
    static constexpr u32 TextureCountMask = 7;
    static constexpr s32 MaxTextures = 7;

    MaterialExtension* pExtensions = nullptr;         // +0x00: a ring
    u8 reserved08[8] = {};
    const nn::gfx::BlendState* pBlend = nullptr;      // +0x10
    u8 reserved18[8] = {};
    const ShaderProgram* const* ppPrograms = nullptr; // +0x20
    const u32* pCombiner = nullptr;                   // +0x28
    const TextureMap* pTextures = nullptr;            // +0x30
    u8 reserved38[0x18] = {};
    const ShaderParams* pParams = nullptr;            // +0x50
    u32 flags = 0;                                    // +0x58
    SamplerChoice samplers[MaxTextures];              // +0x5c

    bool IsDrawn() const { return (flags & Flag_Drawn) != 0; }
    bool ClearsFromFramebuffer() const { return (flags & Flag_ClearsFromFramebuffer) != 0; }
    s32 GetTextureCount() const { return static_cast<s32>(flags >> TextureCountShift & TextureCountMask); }
    u32 GetRasterizer() const { return flags >> RasterizerShift & RasterizerMask; }
    /// Its effects (a blur, a shadow, a glow), when it has one that is on
    Effects* GetActiveEffects() const;
    Effects* GetEffects() const;

    /// Binds the program, the constants and the textures. pView: the view's block; bufferIndex: the frame's buffer
    void SetUp(DrawState& state, const GraphicsResource& resource, s32 program, const nn::gfx::GpuAddress& view, u32 bufferIndex,
               const ConstantsRef& constants) const;
};
static_assert(NN_OFFSETOF(Material, pParams) == 0x50);
static_assert(NN_OFFSETOF(Material, samplers) == 0x5c);

namespace UniformSlot {
constexpr s32 Params = 0;
constexpr s32 View = 1;
constexpr s32 Mask = 2;
constexpr s32 FontSheet = 3;
constexpr s32 Pane = 4;
constexpr s32 Effect = 5;
}  // namespace UniformSlot
namespace StorageSlot {
constexpr s32 Pane = 6;
constexpr s32 Glyphs = 12;
}  // namespace StorageSlot
constexpr u32 kMaskBlockSize = 0x40;

/// What the material's and an effect's draws bind alike
void BindParams(DrawState& state, const ShaderParams& params, u32 bufferIndex);
void BindConstants(DrawState& state, const ConstantsRef& constants);
void BindView(DrawState& state, const nn::gfx::GpuAddress& view);
void BindMask(DrawState& state, const nn::gfx::GpuAddress& mask);

}  // namespace ui2d
