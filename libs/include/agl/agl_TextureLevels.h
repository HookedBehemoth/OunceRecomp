#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"

namespace agl::record {

/// A texture's lower levels are made from its first (texture_levels_make). option: the program's variation, for 2D textures
/// (0: the default; what the variations do is not known). Nothing for a texture with one level or a depth format
void MakeTextureLevels(DrawHolder& holder, const RegisteredTextureData& texture, s32 option);

/// A two-dimensional texture's lower levels are drawn, each from the one above (texture_mip_chain_draw)
void DrawTextureLevels(DrawHolder& holder, const RegisteredTextureData& texture);

}  // namespace agl::record
