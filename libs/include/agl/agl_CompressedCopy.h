#pragma once

#include "agl/agl_TextureSampling.h"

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
void CompressTexture(DrawHolder& holder, const TextureSamplerData& from, const RegisteredTextureData& to, const TextureCopyRange& range);
/// All the levels both have, with another program (texture_copy_levels)
void CompressTextureLevels(DrawHolder& holder, const RegisteredTextureData& from, const RegisteredTextureData& to);
}  // namespace record

}  // namespace agl
