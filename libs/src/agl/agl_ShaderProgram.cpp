// A program's block and texture locations by name
#include <cstring>

#include "agl/agl_DirtyWord.h"
#include "agl/agl_ShaderReflection.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_ResourceBackend.h"

namespace agl {

namespace {

void ResolveWhenDirty(const ShaderProgram& program) {
    UpdateDirty(program.createState.lock, [&](u32 bits) { const_cast<ShaderProgram&>(program).Resolve(bits); });
}

template <typename FindStageSlot>
u32 FindLocation(const ShaderProgram& program, FindStageSlot findStageSlot) {
    LocationBuilder builder;
    for (s32 stage = 0; stage < StageCount; stage++) {
        ResolveWhenDirty(program);
        s32 slot = SlotNone;
        if ((StageBits[stage] & program.stageMask) != 0) {
            ResolveWhenDirty(program);
            const ShaderStageReflection* pReflection = GetReflection(program, stage);
            if (pReflection != nullptr) slot = findStageSlot(*pReflection);
        }
        builder.Add(stage, slot);
    }
    return builder.GetLocation();
}

}  // namespace

u32 ShaderProgram::FindUniformBlockLocation(const char* pName) const {
    return FindLocation(*this, [&](const ShaderStageReflection& reflection) {
        return FindSlot(reflection.pUniformBlocks, reflection.uniformBlockCount, pName);
    });
}

u32 ShaderProgram::FindStorageBlockLocation(const char* pName) const {
    return FindLocation(*this, [&](const ShaderStageReflection& reflection) {
        return FindSlot(reflection.pStorageBlocks, reflection.storageBlockCount, pName);
    });
}

u32 ShaderProgram::FindTextureLocation(const char* pName) const {
    return FindLocation(*this, [&](const ShaderStageReflection& reflection) {
        return FindSlot(reflection.pTextures, reflection.textureCount, pName);
    });
}

// shader_program_dtor
void ShaderProgram::Destroy() {
    constexpr u64 VariationsSize = 0x38;
    *reinterpret_cast<const void**>(this) = engine::pShaderProgramVirtuals;
    FreeLocations();
    if (variation == 0) {
        auto* pHolder = const_cast<ShaderProgramVariations*>(pVariations);
        if (pHolder != nullptr) {
            ReleaseVariationPrograms(reinterpret_cast<u8*>(pHolder) + 8);
            DeleteObject(pHolder, VariationsSize);
        }
        pVariations = nullptr;
    }
    u8 programFlags = flags;
    if ((programFlags & Flag_Ready) != 0) {
        nn::gfx::GetResourceBackend().ProgramFinalize(&nvnProgram);
        programFlags = flags;
    }
    flags = static_cast<u8>(programFlags & ~Flag_Ready);
}

}  // namespace agl
