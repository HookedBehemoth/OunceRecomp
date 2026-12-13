#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"

namespace agl {
struct TextureSamplerData;
struct Viewport;
}  // namespace agl

namespace agl::record {

/// A texture's lower levels are made from its first (texture_levels_make). option: the program's variation, for 2D textures
/// (0: the default; what the variations do is not known). Nothing for a texture with one level or a depth format
void MakeTextureLevels(DrawHolder& holder, const TextureData& texture, s32 option);

/// A texture's lower levels are drawn, each from the one above, layer by layer (a 3D texture's depth, an array's layers,
/// a cube's faces); types without a program of their own (1D, 1D array, multisample) only have their targets set
GUEST_REPLACE(texture_mip_chain_draw) void DrawTextureLevels(const TextureData& texture, DrawHolder& holder);

/// A level of a 2D texture on the viewport, at the scale and the position (texture_mip_level_draw_2d)
GUEST_REPLACE(texture_mip_level_draw_2d) void DrawTextureLevel2d(f32 level, DrawHolder& holder, TextureSamplerData* pSampler,
                                                                 const Viewport* pViewport, const f32* pScale, const f32* pPosition);

}  // namespace agl::record
