#pragma once

#include "agl/agl_TextureSampling.h"
#include "engine/engine_Boundary.h"

namespace agl {
struct DrawHolder;

/// Layers and levels of a texture from others of another. Drawn as blocks: a level's pixels are the blocks of the
/// compressed texture
struct TextureCopyRange {
    static constexpr s32 kAllLayers = 0;

    s32 layerCount = 1;
    s32 levelCount = 1;
    s32 toLayer = 0;
    s32 toLevel = 0;
    s32 fromLayer = 0;
    s32 fromLevel = 0;
};

namespace record {
/// Compresses a texture into a block compressed one (f_8353c990)
void CompressTexture(DrawHolder& holder, const TextureData& from, const TextureData& to, const TextureCopyRange& range);
/// All the levels both have, with another program (texture_copy_levels)
void CompressTextureLevels(DrawHolder& holder, const TextureData& from, const TextureData& to);
/// The sampler's level of a layer to the whole viewport as blocks of the encoding, by TextureCompress
GUEST_REPLACE(texture_compress_source_draw) void DrawCompressSource(DrawHolder& holder, TextureSamplerData& source, u32 level, u32 layer, s32 encoding);
/// The same by TextureCompressHq
GUEST_REPLACE(texture_compress_hq_source_draw) void DrawCompressHqSource(DrawHolder& holder, TextureSamplerData& source, u32 level, u32 layer, s32 encoding);
}  // namespace record

}  // namespace agl
