#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_ShaderProgramArchive.h"
#include "nn/types.h"

namespace gsys {

/// The engine's own programs, by their index in SystemPrograms' archive
enum class SystemProgram : s32 {
    GBufferMerge = 0,
    MaterialIdDepth = 3,   // the G-buffer's material ID as a depth
    Reduce = 6,            // the frame output's copy and the scene colour's reduction
    Spread = 7,            // the snapshot models' spread
};

/// The engine's own programs (gsys_system_programs_create makes it; gfx_graphics_init sets them up with
/// shader_programs_by_name_setup)
struct SystemPrograms {
    const void* pVirtuals;                // +0x00
    agl::ShaderProgramArchive archive;    // +0x08
};
static_assert(NN_OFFSETOF(SystemPrograms, archive) == 0x8);
static_assert(sizeof(SystemPrograms) == 0x90);

__attribute__((weak)) extern SystemPrograms* s_pSystemPrograms;

inline const agl::ShaderProgram& GetSystemProgram(SystemProgram index) {
    return s_pSystemPrograms->archive.pPrograms[nn::util::ToUnderlying(index)];
}
inline const agl::ShaderProgramVariations& GetSystemProgramVariations(SystemProgram index) {
    return *GetSystemProgram(index).pVariations;
}

}  // namespace gsys
