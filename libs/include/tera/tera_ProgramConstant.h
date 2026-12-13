#pragma once

#include "agl/agl_ProgramConstant.h"

// tera's programs' constants (agl::ProgramConstant): their lists as tera_common_programs_init gives them, one case a
// program (its table of program names: draw_texture, draw_texture_partial, ..., gen_normalmap, ...); programs of one
// kind share a list

namespace tera {

/// draw_texture (DrawGlobals::Programs::bake) and draw_texture_partial: 5 slots
enum class DrawTextureConstant : u32 {
    PosMtx = 0,        // cPosMtx
    TexMtx = 1,        // cTexMtx
    ColorOffset = 2,   // cColorOffset[0]
    TargetInfo = 3,    // cTargetInfo
    TextureInfo = 4,   // cTextureInfo
};

/// gen_normalmap (DrawGlobals::Programs::normal_map) and gen_normalmap_partial: 6 slots
enum class GenNormalmapConstant : u32 {
    PosMtx = 0,        // cPosMtx
    TexMtx = 1,        // cTexMtx
    MatMtx = 2,        // cMatMtx
    TargetInfo = 3,    // cTargetInfo
    TextureInfo = 4,   // cTextureInfo
    WorldInfo = 5,     // cWorldInfo
};

}  // namespace tera

AGL_PROGRAM_CONSTANT(tera::DrawTextureConstant);
AGL_PROGRAM_CONSTANT(tera::GenNormalmapConstant);
