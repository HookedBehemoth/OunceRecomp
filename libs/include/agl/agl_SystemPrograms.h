#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_ShaderProgramArchive.h"
#include "sead/sead_PtrArray.h"

namespace agl {

/// agl's own programs (its shader manager): one for each SystemShaderProgram, found in its archives
struct SystemPrograms {
    static constexpr s32 ProgramCount = nn::util::ToUnderlying(SystemShaderProgram::Count);
    static constexpr s32 ArchiveCount = 7;

    const void* pVirtuals;                           // +0x000
    sead::PtrArray<const ShaderProgram> programs;    // +0x008
    const ShaderProgram* programPlaces[ProgramCount];   // +0x018: programs' room
    ShaderProgramArchive archives[ArchiveCount];     // +0x868

    /// The constructor, inlined in its createInstance: no program yet
    void Construct();
};
static_assert(NN_OFFSETOF(SystemPrograms, programs) == 0x8);
static_assert(NN_OFFSETOF(SystemPrograms, programPlaces) == 0x18);
static_assert(NN_OFFSETOF(SystemPrograms, archives) == 0x868);
static_assert(sizeof(SystemPrograms) == 0xc20);
__attribute__((weak)) extern SystemPrograms* s_pSystemPrograms;

}  // namespace agl
