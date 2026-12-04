#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_TextureSampling.h"

namespace gsys {

/// A map's texture, which a compute shader fills (the game decides when, and with what)
struct MapFrame {
    /// What the shader reads (its members differ by program)
    struct Values {
        u8 values[0x90];
    };

    u8 reserved00[0x10] = {};
    agl::RegisteredTextureData texture;   // +0x10: the written one

    /// (f_809eb8b0)
    void Fill(agl::DrawHolder& holder, const agl::ShaderProgram& program, const Values& values) const;
};
static_assert(sizeof(MapFrame::Values) == 0x90);
static_assert(NN_OFFSETOF(MapFrame, texture) == 0x10);

}  // namespace gsys
