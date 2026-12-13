#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "nn/types.h"
#include "tera/tera_ProgramConstant.h"

namespace tera {

struct Resource;

/// What makes a tile's normal map
class NormalMapResource {
public:
    /// Draws the normal map from the first of the resources (a null ends them) that is a height map; false: none is ready
    GUEST_REPLACE(tera_normalmap_resource_draw) bool Draw(agl::DrawHolder& holder, const agl::TextureData& target, const Resource* const* resources) const;

private:
    const void* m_Virtuals;
    f32 m_HeightScale;   // +0x8

    friend struct NormalMapLayoutAssert;
};

struct NormalMapLayoutAssert {
    static_assert(NN_OFFSETOF(NormalMapResource, m_HeightScale) == 0x8);
};

/// Draws a normal map from a height map (tera_normalmap_draw)
void DrawNormalMap(agl::DrawHolder& holder, const agl::TextureData& target, const agl::TextureData& heights, f32 scale);

struct NormalMapBlocks {
    f32 block[6][4] = {};
};

/// The order the blocks are set in, each the block of its constant
constexpr GenNormalmapConstant NormalMapBlockOrder[6] = {GenNormalmapConstant::TargetInfo, GenNormalmapConstant::TextureInfo,
                                                        GenNormalmapConstant::WorldInfo,  GenNormalmapConstant::PosMtx,
                                                        GenNormalmapConstant::TexMtx,     GenNormalmapConstant::MatMtx};

NormalMapBlocks CalcNormalMapBlocks(f32 scale, u16 outputWidth, u16 inputWidth);

}  // namespace tera
