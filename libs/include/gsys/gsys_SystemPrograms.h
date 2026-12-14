#pragma once

#include "agl/agl_Draw.h"
#include "nn/types.h"

namespace gsys {

/// The system's graphics programs by name (f_80fb2ae0 makes it: 0xb0 bytes, its disposer at +0x90;
/// gfx_graphics_init sets them up with shader_programs_by_name_setup)
struct SystemPrograms {
    /// The programs' table (its first part)
    struct List {
        u8 reserved000[8] = {};
        const agl::ShaderProgramVariations* pGBufferMerge = nullptr;   // +0x008
        u8 reserved010[0x458 - 0x10] = {};
        const agl::ShaderProgramVariations* pMaterialIdDepth = nullptr;   // +0x458: the G-buffer's material ID drawn
                                                                          // as a depth
        u8 reserved460[0x8a8 - 0x460] = {};
        const agl::ShaderProgramVariations* pReduce = nullptr;         // +0x8a8: the frame output's copy and the scene
                                                                       // colour's reduction
        u8 reserved8b0[0xa10 - 0x8b0] = {};
        agl::ShaderProgram spread;                                     // +0xa10: the snapshot models' spread
    };
    static_assert(NN_OFFSETOF(List, pGBufferMerge) == 0x8);
    static_assert(NN_OFFSETOF(List, pMaterialIdDepth) == 0x458);
    static_assert(NN_OFFSETOF(List, pReduce) == 0x8a8);
    static_assert(NN_OFFSETOF(List, spread) == 0xa10);

    u8 reserved00[0x40] = {};
    const List* pList = nullptr;   // +0x40
};
static_assert(NN_OFFSETOF(SystemPrograms, pList) == 0x40);

/// The engine's system programs
__attribute__((weak)) extern const SystemPrograms* const s_pSystemPrograms;

}  // namespace gsys
