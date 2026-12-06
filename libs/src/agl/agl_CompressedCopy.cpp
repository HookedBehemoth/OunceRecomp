#include "agl/agl_CompressedCopy.h"

#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"

// Block compressed textures, drawn as textures whose pixels are the blocks

namespace agl::record {

namespace {

constexpr s32 kProgram_Compress = 138;
constexpr s32 kProgram_CompressLevels = 139;
constexpr u32 kBlockSize = 4;
constexpr u32 kBlockBits = 2;

using Shape = DynamicTextureShape;

struct TextureView {
    u32 words[4] = {};
};

/// How a format's blocks are written: as integers of 2 or 4 x 32 bits
struct BlockFormat {
    static constexpr u32 kRg32ui = 0x2c;
    static constexpr u32 kRgba32ui = 0x2f;

    u32 nvnFormat = 0;
    s32 encoding = 0;
    bool isDrawn = true;
};

BlockFormat GetBlockFormat(TextureFormat format) {
    switch (format) {
    case TextureFormat::BC1_Unorm:
    case TextureFormat::BC1_UnormSrgb: return {BlockFormat::kRg32ui, 0};
    case TextureFormat::BC3_Unorm:
    case TextureFormat::BC3_UnormSrgb: return {BlockFormat::kRgba32ui, 1};
    case TextureFormat::BC4_Unorm: return {BlockFormat::kRg32ui, 2};
    case TextureFormat::BC4_Snorm: return {BlockFormat::kRg32ui, 3};
    case TextureFormat::BC5_Unorm: return {BlockFormat::kRgba32ui, 4};
    case TextureFormat::BC5_Snorm: return {BlockFormat::kRgba32ui, 5};
    case TextureFormat::BC2_Unorm:
    case TextureFormat::BC2_UnormSrgb:
    case TextureFormat::BC7_Unorm:
    case TextureFormat::BC7_UnormSrgb: return {0, 0, false};
    default: return {};
    }
}

bool HasLayers(const Shape& shape) {
    return shape.type == Shape::Type_2dArray || shape.type == Shape::Type_2dMultisampleArray || shape.type == Shape::Type_Cube ||
           shape.type == Shape::Type_CubeArray;
}

s32 GetLayerCount(const Shape& shape) { return std::max<s32>(HasLayers(shape) ? shape.depth : 1, shape.depth); }

/// The layers, or of a three-dimensional texture the slices of the level
s32 GetLevelLayerCount(const Shape& shape, s32 level) {
    return std::max<s32>(HasLayers(shape) ? shape.depth : 1, shape.depth >> level);
}

/// A level's size; of a one-dimensional array the height is the layers'
struct LevelSize {
    LevelSize(const Shape& shape, u32 level)
        : width(std::max<u32>(shape.width >> level, 1)),
          height(std::max<u32>(shape.type == Shape::Type_1dArray ? shape.height : 1u, shape.height >> level)) {}
    u32 width;
    u32 height;
};

/// Draws a level of a layer to the whole viewport (f_83559c60, f_8093a160)
void DrawSource(DrawHolder& holder, s32 programIndex, TextureSampler& source, const Shape& shape, u32 level, u32 layer, s32 encoding) {
    enum Constant : u32 { Constant_TexelSize, Constant_Level, Constant_Layer, Constant_Face };
    constexpr s32 kVariationsOfEncoding = 5;
    constexpr u32 kFaceCount = 6;
    const LevelSize size(shape, level);

    s32 variation = -1;
    f32 layerCoordinate = static_cast<f32>(layer);
    s32 face = 0;
    switch (shape.type) {
    case Shape::Type_2d: variation = 0; break;
    case Shape::Type_3d:
        variation = 2;
        layerCoordinate = (layerCoordinate + 0.5f) / static_cast<f32>(std::max<u32>(shape.depth >> level, 1));
        break;
    case Shape::Type_2dArray: variation = 1; break;
    case Shape::Type_Cube:
    case Shape::Type_CubeArray:
        variation = shape.type == Shape::Type_Cube ? 3 : 4;
        face = static_cast<s32>(layer % kFaceCount);
        layerCoordinate = static_cast<f32>(layer / kFaceCount);
        break;
    default: break;
    }
    const ShaderProgram& program =
        *GetSystemProgram(programIndex).pVariations->GetVariation(static_cast<u32>(std::max(variation + encoding * kVariationsOfEncoding, 0)));

    BindProgram(holder, program);
    const auto set = [&](Constant constant, const auto& value) { SetConstant(holder, program, constant, &value, sizeof value); };
    const f32 texelSize[4] = {1.0f / static_cast<f32>(size.width), 1.0f / static_cast<f32>(size.height)};
    set(Constant_TexelSize, texelSize);
    set(Constant_Level, static_cast<f32>(level));
    set(Constant_Layer, layerCoordinate);
    set(Constant_Face, face);
    BindTexture(holder, program, 0, source);
    BindVertexStates(holder, GetShapeVertexArrays().screenQuad);
    BindVertexBuffers(holder, GetShapeVertexArrays().screenQuad);
    const auto& indices = reinterpret_cast<const IndexStream&>(GetShapeMeshes().screenQuad);
    DrawIndices(holder, indices, indices.primitive, 1);
}

/// A layer's level (f_80939d90)
void CompressLevel(DrawHolder& holder, s32 programIndex, const RegisteredTextureData& from, TextureSampler& source, const RegisteredTextureData& to, u32 toLayer,
                   u32 toLevel, u32 fromLayer, u32 fromLevel) {
    const BlockFormat format = GetBlockFormat(to.format);
    if (!format.isDrawn) return;

    const void* pTexture = GetRenderManager().GetTexture(to.textureId).pNvnTexture;
    TextureView view;
    nn::gfx::TextureView::SetDefaults(&view);
    nn::gfx::TextureView::SetTarget(&view, to.shape.type);
    nn::gfx::TextureView::SetFormat(&view, format.nvnFormat);
    nn::gfx::TextureView::SetLevels(&view, static_cast<s32>(toLevel), 1);
    nn::gfx::TextureView::SetLayers(&view, static_cast<s32>(toLayer), 1);

    nn::gfx::RenderingInfo rendering;
    rendering.colorAttachmentCount = 1;
    rendering.colorAttachments[0].pTexture = pTexture;
    rendering.colorAttachments[0].pView = &view;
    rendering.colorAttachments[0].format = format.nvnFormat;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.BeginRendering(rendering);

    // The level's pixels, in whole blocks
    const LevelSize size(to.shape, toLevel);
    const auto inBlocks = [&](u32 pixels) {
        const u32 whole = (pixels + kBlockSize - 1) & ~(kBlockSize - 1);
        return static_cast<f32>(((whole << toLevel) >> kBlockBits) >> toLevel);
    };
    LocalBuffer buffer;
    buffer.SetSize({inBlocks(size.width), inBlocks(size.height)});
    SetViewport(holder, buffer.viewport, buffer.buffer);

    holder.labels[0] = engine::pEmptyString;
    holder.savedFlags |= DrawHolder::SavedFlag_State;
    holder.stateFlags |= DrawHolder::StateFlag_Saved;
    DrawSource(holder, programIndex, source, from.shape, fromLevel, fromLayer, format.encoding);
    cmd.EndRendering();
    const u8 saved = holder.savedFlags;
    holder.savedFlags = static_cast<u8>(saved & ~DrawHolder::SavedFlag_State);
    holder.stateFlags &= static_cast<u8>(~DrawHolder::StateFlag_Saved);
    if ((saved & DrawHolder::SavedFlag_Label) != 0) holder.stateFlags |= DrawHolder::StateFlag_Saved;
    Barrier(holder, reinterpret_cast<const BarrierTarget&>(from), {BarrierStages::OrderMask | BarrierStages::ZCull});
}

void Compress(DrawHolder& holder, s32 programIndex, const RegisteredTextureData& from, const RegisteredTextureData& to,
              const TextureCopyRange& range) {
    Barrier(holder, reinterpret_cast<const BarrierTarget&>(from), {BarrierStages::OrderMask | BarrierStages::ZCull});
    DrawState state;
    Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    Apply(holder, state);

    Sampler sampler(false);
    sampler.Set(const_cast<RegisteredTextureData*>(&from));
    auto& data = reinterpret_cast<TextureSamplerData&>(sampler.Get());
    data.desc.magFilter = 0;
    data.desc.minFilter = 0;
    data.desc.mipFilter = 1;
    constexpr u32 kDirty_Filter = 4;
    data.dirty |= kDirty_Filter;

    for (s32 level = 0; level < range.levelCount; level++) {
        const s32 toLevel = std::clamp<s32>(level + range.toLevel, 0, std::max<s32>(to.shape.levels - 1, 0));
        const s32 fromLevel = std::clamp<s32>(level + range.fromLevel, 0, std::max<s32>(from.shape.levels - 1, 0));
        const s32 layerCount = range.layerCount == TextureCopyRange::kAllLayers
                                   ? std::max(GetLevelLayerCount(from.shape, level), GetLevelLayerCount(to.shape, level))
                                   : range.layerCount;
        for (s32 layer = 0; layer < layerCount; layer++) {
            const s32 toLayer = std::clamp<s32>(layer + range.toLayer, 0, std::max<s32>(GetLayerCount(to.shape) - 1, 0));
            const s32 fromLayer = std::clamp<s32>(layer + range.fromLayer, 0, std::max<s32>(GetLayerCount(from.shape) - 1, 0));
            CompressLevel(holder, programIndex, from, sampler.Get(), to, static_cast<u32>(toLayer), static_cast<u32>(toLevel), static_cast<u32>(fromLayer),
                          static_cast<u32>(fromLevel));
        }
    }
}

}  // namespace

void CompressTexture(DrawHolder& holder, const TextureSamplerData& from, const RegisteredTextureData& to, const TextureCopyRange& range) {
    Compress(holder, kProgram_Compress, from, to, range);
}

void CompressTextureLevels(DrawHolder& holder, const RegisteredTextureData& from, const RegisteredTextureData& to) {
    TextureCopyRange range;
    range.layerCount = TextureCopyRange::kAllLayers;
    range.levelCount = std::min<s32>(from.shape.levels, to.shape.levels);
    Compress(holder, kProgram_CompressLevels, from, to, range);
}

}  // namespace agl::record
