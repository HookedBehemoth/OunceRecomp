#include "agl/agl_CompressedCopy.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/util/util_BitUtil.h"

// Block compressed textures, drawn as textures whose pixels are the blocks

namespace agl::record {

namespace {

constexpr u32 kBlockSize = 4;
constexpr u32 kBlockBits = 2;

using Shape = DynamicTextureShape;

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

s32 GetLayerCount(const Shape& shape) { return nn::util::Max<s32>(HasLayers(shape) ? shape.depth : 1, shape.depth); }

/// The layers, or of a three-dimensional texture the slices of the level
s32 GetLevelLayerCount(const Shape& shape, s32 level) {
    return nn::util::Max<s32>(HasLayers(shape) ? shape.depth : 1, shape.depth >> level);
}

/// A level's size; of a one-dimensional array the height is the layers'
struct LevelSize {
    LevelSize(const Shape& shape, u32 level)
        : width(nn::util::Max<u32>(shape.width >> level, 1)),
          height(nn::util::Max<u32>(shape.type == Shape::Type_1dArray ? shape.height : 1u, shape.height >> level)) {}
    u32 width;
    u32 height;
};

/// Draws a level of a layer to the whole viewport (texture_compress_source_draw, texture_compress_hq_source_draw)
void DrawSource(DrawHolder& holder, SystemShaderProgram programIndex, TextureSampler& source, const Shape& shape, u32 level, u32 layer, s32 encoding) {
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
        layerCoordinate = (layerCoordinate + 0.5f) / static_cast<f32>(nn::util::Max<u32>(shape.depth >> level, 1));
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
        *GetSystemProgramVariations(programIndex).GetVariation(static_cast<u32>(nn::util::Max(variation + encoding * kVariationsOfEncoding, 0)));

    BindProgram(program, holder);
    const auto set = [&](ProgramConstant constant, const auto& value) { SetConstant(holder, program, constant, value); };
    const f32 texelSize[4] = {1.0f / static_cast<f32>(size.width), 1.0f / static_cast<f32>(size.height)};
    set(TextureCompressConstant::TexSizeRCP, texelSize);
    set(TextureCompressConstant::ReferLevel, static_cast<f32>(level));
    set(TextureCompressConstant::ReferSlice, layerCoordinate);
    set(TextureCompressConstant::ReferFace, face);
    BindTexture(program, holder, 0, source);
    BindVertexStates(GetShapeVertexArrays().screenQuad, holder);
    BindVertexBuffers(GetShapeVertexArrays().screenQuad, holder);
    const auto& indices = GetShapeMeshes().screenQuad.triangles;
    DrawIndices(indices, holder, indices.primitive, 1);
}

}  // namespace

void DrawCompressSource(DrawHolder& holder, TextureSamplerData& source, u32 level, u32 layer, s32 encoding) {
    DrawSource(holder, SystemShaderProgram::TextureCompress, source, source.shape, level, layer, encoding);
}

void DrawCompressHqSource(DrawHolder& holder, TextureSamplerData& source, u32 level, u32 layer, s32 encoding) {
    DrawSource(holder, SystemShaderProgram::TextureCompressHq, source, source.shape, level, layer, encoding);
}

namespace {

/// A layer's level (f_80939d90)
void CompressLevel(DrawHolder& holder, SystemShaderProgram programIndex, const TextureData& from, TextureSampler& source, const TextureData& to, u32 toLayer,
                   u32 toLevel, u32 fromLayer, u32 fromLevel) {
    const BlockFormat format = GetBlockFormat(to.format);
    if (!format.isDrawn) return;

    const NvnTextureObject* pTexture = GetRenderManager().GetTexture(to.textureId).pNvnTexture;
    NvnTextureViewObject view = {};
    nn::gfx::TextureView::SetDefaults(&view);
    nn::gfx::TextureView::SetTarget(&view, static_cast<nn::gfx::NvnTextureTarget>(to.shape.type));
    nn::gfx::TextureView::SetFormat(&view, static_cast<nn::gfx::NvnFormat>(format.nvnFormat));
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
        const u32 whole = nn::util::AlignUp(pixels, kBlockSize);
        return static_cast<f32>(((whole << toLevel) >> kBlockBits) >> toLevel);
    };
    LocalBuffer buffer;
    buffer.SetSize({inBlocks(size.width), inBlocks(size.height)});
    SetViewport(buffer.viewport, holder, buffer.buffer);

    holder.labels[0] = engine::pEmptyString;
    holder.savedFlags |= DrawHolder::SavedFlag_State;
    holder.stateFlags |= DrawHolder::StateFlag_Saved;
    DrawSource(holder, programIndex, source, from.shape, fromLevel, fromLayer, format.encoding);
    cmd.EndRendering();
    const u8 saved = holder.savedFlags;
    holder.savedFlags = static_cast<u8>(saved & ~DrawHolder::SavedFlag_State);
    holder.stateFlags &= static_cast<u8>(~DrawHolder::StateFlag_Saved);
    if ((saved & DrawHolder::SavedFlag_Label) != 0) holder.stateFlags |= DrawHolder::StateFlag_Saved;
    Barrier(from, holder, {BarrierStages::OrderMask | BarrierStages::ZCull});
}

/// Of each level the range's layers, or those both textures have
enum class Layers { OfRange, Common };

void Compress(DrawHolder& holder, SystemShaderProgram programIndex, const TextureData& from, const TextureData& to,
              const TextureCopyRange& range, Layers layers) {
    Barrier(from, holder, {BarrierStages::OrderMask | BarrierStages::ZCull});
    DrawState state;
    Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    Apply(state, holder);

    Sampler sampler(false);
    sampler.Set(const_cast<TextureData*>(&from));
    auto& data = sampler.Get();
    data.desc.magFilter = 0;
    data.desc.minFilter = 0;
    data.desc.mipFilter = 1;
    constexpr u32 kDirty_Filter = 4;
    data.dirty |= kDirty_Filter;

    for (s32 level = 0; level < range.levelCount; level++) {
        const s32 toLevel = nn::util::Clamp<s32>(level + range.toLevel, 0, nn::util::Max<s32>(to.shape.levels - 1, 0));
        const s32 fromLevel = nn::util::Clamp<s32>(level + range.fromLevel, 0, nn::util::Max<s32>(from.shape.levels - 1, 0));
        const s32 layerCount = layers == Layers::Common
                                   ? nn::util::Min(GetLevelLayerCount(from.shape, level), GetLevelLayerCount(to.shape, level))
                                   : range.layerCount;
        for (s32 layer = 0; layer < layerCount; layer++) {
            const s32 toLayer = nn::util::Clamp<s32>(layer + range.toLayer, 0, nn::util::Max<s32>(GetLayerCount(to.shape) - 1, 0));
            const s32 fromLayer = nn::util::Clamp<s32>(layer + range.fromLayer, 0, nn::util::Max<s32>(GetLayerCount(from.shape) - 1, 0));
            CompressLevel(holder, programIndex, from, sampler.Get(), to, static_cast<u32>(toLayer), static_cast<u32>(toLevel), static_cast<u32>(fromLayer),
                          static_cast<u32>(fromLevel));
        }
    }
}

}  // namespace

void CompressTexture(DrawHolder& holder, const TextureData& from, const TextureData& to, const TextureCopyRange& range) {
    Compress(holder, SystemShaderProgram::TextureCompress, from, to, range, Layers::OfRange);
}

void CompressTextureRange(const TextureData& from, DrawHolder& holder, const TextureData& to, s32 layerCount, s32 levelCount, s32 toLayer,
                          s32 toLevel, s32 fromLayer, s32 fromLevel) {
    TextureCopyRange range;
    range.layerCount = layerCount;
    range.levelCount = levelCount;
    range.toLayer = toLayer;
    range.toLevel = toLevel;
    range.fromLayer = fromLayer;
    range.fromLevel = fromLevel;
    CompressTexture(holder, from, to, range);
}

namespace {

void CompressCommonLevelsBy(DrawHolder& holder, SystemShaderProgram programIndex, const TextureData& from, const TextureData& to) {
    TextureCopyRange range;
    range.levelCount = nn::util::Min<s32>(from.shape.levels, to.shape.levels);
    Compress(holder, programIndex, from, to, range, Layers::Common);
}

}  // namespace

void CompressCommonLevels(const TextureData& from, DrawHolder& holder, const TextureData& to) {
    CompressCommonLevelsBy(holder, SystemShaderProgram::TextureCompress, from, to);
}

void CompressTextureLevels(DrawHolder& holder, const TextureData& from, const TextureData& to) {
    CompressCommonLevelsBy(holder, SystemShaderProgram::TextureCompressHq, from, to);
}

}  // namespace agl::record
