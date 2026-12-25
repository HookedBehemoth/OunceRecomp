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

namespace {

/// A program's location tables, in the order they are freed
enum class LocationTable : s32 { Attributes, Constants, Textures, Images, UniformBlocks, StorageBlocks, Count };

void FreeEntries(const ShaderLocationEntry*& pEntries, u32& count) {
    if (pEntries == nullptr) return;
    sead::FreeOnHeap(const_cast<ShaderLocationEntry*>(pEntries), nullptr);
    pEntries = nullptr;
    count = 0;
}

void FreeTable(ShaderProgram& program, LocationTable table) {
    switch (table) {
    case LocationTable::Attributes: return FreeEntries(program.pAttributeLocations, program.attributeCount);
    case LocationTable::Constants: return FreeEntries(program.pConstantOffsets, program.constantCount);
    case LocationTable::Textures: return FreeEntries(program.pTextureLocations, program.textureCount);
    case LocationTable::Images: return FreeEntries(program.pImageLocations, program.imageCount);
    case LocationTable::UniformBlocks: return FreeEntries(program.pUniformLocations, program.uniformCount);
    case LocationTable::StorageBlocks: return FreeEntries(program.pStorageLocations, program.storageCount);
    case LocationTable::Count: return;
    }
}

}  // namespace

// shader_program_locations_free: each table of the program's own, then of each variation
void ShaderProgram::FreeLocations() {
    for (s32 i = 0; i < nn::util::ToUnderlying(LocationTable::Count); ++i) {
        const auto table = static_cast<LocationTable>(i);
        FreeTable(*this, table);
        for (u32 k = 0; k < pVariations->count; ++k) FreeTable(const_cast<ShaderProgram&>(pVariations->pPrograms[k]), table);
    }
}

// shader_variations_release
void ShaderProgramVariations::Release() {
    if (pPrograms != nullptr) {
        // (the game destroys each through its virtual +0: ShaderProgramArchive made them all agl::ShaderProgram's)
        for (s32 i = static_cast<s32>(count) - 1; i >= 0; --i) const_cast<ShaderProgram&>(pPrograms[i]).Destroy();
        sead::FreeOnHeap(const_cast<ShaderProgram*>(pPrograms), nullptr);
        pPrograms = nullptr;
        count = 0;
    }
    for (u32 i = 0; i < optionCount; ++i) {
        auto& option = const_cast<ShaderProgramOption&>(pOptions[i]);
        if (option.ppValues == nullptr) continue;
        sead::FreeOnHeap(const_cast<const char**>(option.ppValues), nullptr);
        option.ppValues = nullptr;
        option.valueCount = 0;
    }
    if (pOptions != nullptr) {
        sead::FreeOnHeap(const_cast<ShaderProgramOption*>(pOptions), nullptr);
        pOptions = nullptr;
        optionCount = 0;
    }
}

// shader_program_dtor
void ShaderProgram::Destroy() {
    constexpr u64 VariationsSize = 0x38;
    *reinterpret_cast<const void**>(this) = engine::pShaderProgramVirtuals;
    FreeLocations();
    if (variation == 0) {
        auto* pHolder = const_cast<ShaderProgramVariations*>(pVariations);
        if (pHolder != nullptr) {
            pHolder->Release();
            DeleteObject(pHolder, VariationsSize);
        }
        pVariations = nullptr;
    }
    Flag programFlags = flags;
    if (NN_UTIL_HAS_ANY(programFlags, Flag::Ready)) {
        program.Destroy();
        programFlags = flags;
    }
    flags = programFlags & ~Flag::Ready;
}

}  // namespace agl
