#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/types.h"

namespace ui2d {

/// A buffer the resources hold
struct GraphicsBuffer {
    nn::gfx::Buffer buffer;             // +0x00
    u8 reserved48[0x10] = {};
    nn::gfx::GpuAddress address;        // +0x58
    u8 reserved68[0x08] = {};
};
static_assert(sizeof(GraphicsBuffer) == 0x70);

/// The quad all panes are drawn with
struct QuadBuffers {
    GraphicsBuffer vertices;   // +0x00
    GraphicsBuffer indices;    // +0x70
};
static_assert(NN_OFFSETOF(QuadBuffers, vertices.address) == 0x58);
static_assert(NN_OFFSETOF(QuadBuffers, indices.address) == 0xc8);

/// A program in the number of forms its file has; the first of them that is there is bound
struct ShaderProgramEntry {
    u8 reserved00[0x68] = {};
    const nn::gfx::Shader* pShader = nullptr;   // +0x68
};
struct ShaderVariation {
    static constexpr u16 Flag_HasSource = 1u << 2;
    static constexpr u16 Flag_HasIntermediate = 1u << 3;
    static constexpr u16 Flag_HasBinary = 1u << 4;

    const ShaderProgramEntry* pIntermediate = nullptr;   // +0x00
    const ShaderProgramEntry* pBinary = nullptr;         // +0x08
    const ShaderProgramEntry* pSource = nullptr;         // +0x10
};
struct ShaderProgram {
    u8 reserved00[0x20] = {};
    const ShaderVariation* pVariation = nullptr;   // +0x20
    u8 reserved28[0x0c] = {};
    u16 flags = 0;                                 // +0x34: ShaderVariation::Flag_*

    /// Bound for all stages it has, when there is a form of it
    void Bind(nn::gfx::CommandBuffer& commands) const;
};
static_assert(NN_OFFSETOF(ShaderProgram, flags) == 0x34);

/// The parameters a material's shader archive has
struct ShaderBlockInfo {
    u8 reserved00[0x1a] = {};
    u16 size = 0;   // +0x1a
    u8 reserved1c[4] = {};
};
static_assert(sizeof(ShaderBlockInfo) == 0x20);
struct ShaderOption {
    u8 reserved00[0x10] = {};
    const u32* pValues = nullptr;   // +0x10: what the block holds for each choice
    u8 reserved18[4] = {};
    u16 offset = 0;                 // +0x1c: in the block, from 1 on; 0: not in it
    u8 reserved1e[2] = {};
    u32 keyMask = 0;                // +0x20
    u8 keyIndex = 0;                // +0x24
    u8 keyShift = 0;                // +0x25
    u8 reserved26[2] = {};

    u32 GetChoice(const u32* pKeys) const { return (keyMask & pKeys[keyIndex]) >> (keyShift & 0x1f); }
};
static_assert(sizeof(ShaderOption) == 0x28);
struct ShaderParamResource {
    u8 reserved00[0x08] = {};
    const ShaderOption* pOptions = nullptr;            // +0x08
    u8 reserved10[0x48] = {};
    const ShaderBlockInfo* pUniformBlocks = nullptr;   // +0x58
    u8 reserved60[0x10] = {};
    const ShaderBlockInfo* pStorageBlocks = nullptr;   // +0x70
    u8 reserved78[0x6c] = {};
    u16 optionCount = 0;                               // +0xe4
    u8 reservede6[0x0d] = {};
    s8 uniformBlockIndex = 0;                          // +0xf3: negative: none
    u8 reservedf4[4] = {};
    s8 storageBlockIndex = 0;                          // +0xf8
};
static_assert(NN_OFFSETOF(ShaderParamResource, uniformBlockIndex) == 0xf3);
static_assert(NN_OFFSETOF(ShaderParamResource, storageBlockIndex) == 0xf8);

/// The values of a material's shader parameters, a buffer for each frame that is in flight
struct ShaderParams {
    const ShaderParamResource* pResource = nullptr;   // +0x00
    u8 reserved08[0x10] = {};
    const u32* pKeys = nullptr;                       // +0x18: the options' choices, as bits
    u8 reserved20[0x20] = {};
    const nn::gfx::Buffer* pBuffers = nullptr;        // +0x40
    u64 bufferSize = 0;                               // +0x48
    u8 reserved50[8] = {};
    u32* pChanged = nullptr;                          // +0x58: a bit for each option
    u32* pBufferChanged = nullptr;                    // +0x60: the same for each buffer: what it does not have yet
    s32 bufferCount = 0;                              // +0x68
    s32 changedWordCount = 0;                         // +0x6c
    s32 unk70 = 0;
    u8 changedFlags = 0;                              // +0x74
    u8 outOfDate = 0;                                 // +0x75: a bit for each buffer

    static constexpr u8 ChangedFlag_Any = 1u << 0;
    static constexpr s32 OptionsInWord = 32;

    /// The frame's buffer gets the options that changed (nn::g3d::ShadingModelObj's, as 3D materials do; f_80451ba0)
    GUEST_REPLACE(shader_params_update) void Update(s32 bufferIndex);

    /// The size of the block in the buffer; 0: none
    u16 GetBlockSize() const;

private:
    void SpreadChanges();
};
static_assert(NN_OFFSETOF(ShaderParams, pBuffers) == 0x40);
static_assert(NN_OFFSETOF(ShaderParams, pChanged) == 0x58);
static_assert(NN_OFFSETOF(ShaderParams, outOfDate) == 0x75);

/// Which of the samplers a texture is read with
struct SamplerChoice {
    u8 wrapU = 0;
    u8 wrapV = 0;
    u8 filter = 0;
    u8 mipFilter = 0;
};

struct SamplerSlot {
    nn::gfx::DescriptorSlot slot;
    void* pSampler = nullptr;
};

/// What all layouts draw with
struct GraphicsResource {
    // (the last three are 0, 2 and 3 for a picture that was drawn into a capture before)
    static constexpr s32 BlendCount = 8;
    static constexpr s32 Blend_Capture0 = 5;
    static constexpr s32 Blend_Capture2 = 6;
    static constexpr s32 Blend_Capture3 = 7;
    static constexpr s32 Blend_EffectLayer = 1;   // an effect's textures are drawn with
    static constexpr s32 RasterizerCount = 3;
    static constexpr s32 WrapCount = 5;
    static constexpr s32 FilterCount = 2;
    static constexpr usize VertexSize = 0x18;

    nn::gfx::BlendState blends[BlendCount];                 // +0x000
    nn::gfx::RasterizerState rasterizers[RasterizerCount];   // +0x140
    SamplerSlot samplers[WrapCount][WrapCount][FilterCount][FilterCount];   // +0x1d0: by a SamplerChoice
    QuadBuffers quadMemory;                                  // +0x810
    const QuadBuffers* pQuad = nullptr;                      // +0x8f0
    s32 vertexCount = 0;                                     // +0x8f8
    s32 indexCount = 0;                                      // +0x8fc
    nn::gfx::PrimitiveTopology topology{};                   // +0x900
    u8 reserved904[4] = {};
    GraphicsBuffer emptyMask;                                // +0x908: the mask's block of panes without a mask
    GraphicsBuffer reserved978;
    GraphicsBuffer reserved9e8;
    void* unka58 = nullptr;
    void* unka60 = nullptr;
    nn::gfx::VertexState vertexState;                        // +0xa68
    u8 reserveda88[8] = {};
    nn::gfx::DescriptorSlot emptyTexture;                    // +0xa90

    const nn::gfx::DescriptorSlot& GetSampler(const SamplerChoice& choice) const {
        return samplers[choice.wrapU][choice.wrapV][choice.filter][choice.mipFilter].slot;
    }
    const nn::gfx::BlendState* GetCaptureBlend(const nn::gfx::BlendState* pBlend) const {
        if (pBlend == &blends[0]) return &blends[Blend_Capture0];
        if (pBlend == &blends[2]) return &blends[Blend_Capture2];
        if (pBlend == &blends[3]) return &blends[Blend_Capture3];
        return pBlend;
    }
    const nn::gfx::DescriptorSlot& GetTextSampler() const { return samplers[2][2][1][1].slot; }
};
static_assert(NN_OFFSETOF(GraphicsResource, rasterizers) == 0x140);
static_assert(NN_OFFSETOF(GraphicsResource, samplers) == 0x1d0);
static_assert(NN_OFFSETOF(GraphicsResource, pQuad) == 0x8f0);
static_assert(NN_OFFSETOF(GraphicsResource, emptyMask.address) == 0x960);
static_assert(NN_OFFSETOF(GraphicsResource, vertexState) == 0xa68);
static_assert(NN_OFFSETOF(GraphicsResource, emptyTexture) == 0xa90);

}  // namespace ui2d
