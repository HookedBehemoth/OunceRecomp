// How a program is made and its locations are found
#include "agl/agl_DirtyWord.h"
#include "agl/agl_GameLayer.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_ShaderReflection.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_Shader.h"

namespace agl {

namespace {

constexpr s32 kMaxShaders = 7;
constexpr const char* kGlobalParams = "globalParams";

/// An NVNshaderData
void ResolveWhenDirty(ShaderProgram& program) {
    UpdateDirty(program.createState.lock, [&](u32 bits) { program.Resolve(bits); });
}

/// find(reflection) of each stage the program has
template <typename F>
u32 UpdateLocation(ShaderProgram& program, u32 location, F&& find) {
    LocationBuilder builder(location);
    for (s32 stage = 0; stage < StageCount; stage++) {
        ResolveWhenDirty(program);
        s32 slot = SlotNone;
        if ((StageBits[stage] & program.stageMask) != 0) {
            const ShaderStageReflection* pReflection = GetReflection(program, stage);
            if (pReflection != nullptr) slot = find(*pReflection);
        }
        builder.Add(stage, slot);
    }
    return builder.GetLocation();
}

/// find(reflection, name) for every entry of a list
template <typename F>
void UpdateLocations(ShaderProgram& program, const ShaderLocationEntry* pEntries, u32 count, F&& find) {
    for (u32 i = 0; i < count; i++) {
        ShaderLocationEntry& entry = const_cast<ShaderLocationEntry&>(pEntries[i]);
        entry.location = UpdateLocation(program, entry.location,
                                        [&](const ShaderStageReflection& reflection) { return find(reflection, entry.pName); });
    }
}

/// The slot in the first stage that has the name
u32 FindFirstConstant(ShaderProgram& program, const char* pName) {
    for (s32 stage = 0; stage < StageCount; stage++) {
        ResolveWhenDirty(program);
        if ((StageBits[stage] & program.stageMask) == 0) continue;
        const ShaderStageReflection* pReflection = GetReflection(program, stage);
        if (pReflection == nullptr) continue;
        const ShaderSlotReflection* pEntry = FindEntry(pReflection->pConstants, pReflection->constantCount, pName);
        if (pEntry != nullptr) return static_cast<u32>(pEntry->slot);
    }
    return LocationWord::kNone;
}

const ShaderBlockReflection* FindConstants(const ShaderStageReflection& reflection) {
    const char* pName = engine::pConstantsBlockName;
    const ShaderBlockReflection* pBlock = FindEntry(reflection.pUniformBlocks, reflection.uniformBlockCount, pName);
    if (pBlock != nullptr) return pBlock;
    return FindEntry(reflection.pUniformBlocks, reflection.uniformBlockCount, kGlobalParams);
}

}  // namespace

void ShaderProgram::Create() {
    const bool wasReady = NN_UTIL_HAS_ANY(flags, Flag::Ready);
    flags = flags | Flag::Tried;
    if (wasReady) {
        // (made again: the game gives the stages' source shaders this variation's options first, program_shaders_select)
        for (const ShaderProgramStage& stage : stages) {
            if (stage.pSource != nullptr) engine::Fatal("agl: a shader program with a source shader");   // DEVIATION(no-shader-source-compile)
        }
    }
    if (kind == ShaderProgramKind::kStage8 && stages[0].pReflection != nullptr) {
        constexpr s32 Stage8 = 6;
        stageMask = StageBits[Stage8];
        return;
    }
    if (wasReady) {
        program.Destroy();
        flags = flags & ~Flag::Ready;
    }

    nn::gfx::ShaderStageCode shaders[kMaxShaders] = {};
    s32 count = 0;
    u16 madeStages = 0;
    u32 constantsSize = 0;
    LocationBuilder constants;
    for (s32 stage = 0; stage < StageCount; stage++) {
        const ShaderStageReflection* pReflection = GetReflection(*this, stage);
        if (pReflection == nullptr) continue;
        nn::gfx::ShaderStageCode& shader = shaders[count < kMaxShaders ? count : 0];
        shader.codeAddress = codeAddress + pReflection->codeOffset;
        shader.pControl = pReflection->pControl;
        count++;
        madeStages |= StageBits[stage];
        const ShaderBlockReflection* pConstants = FindConstants(*pReflection);
        if (pConstants == nullptr) continue;
        constantsSize = pConstants->size;
        constants.Add(stage, pConstants->slot);
    }
    if (program.Create(count, shaders)) {
        stageMask = madeStages;
        flags = flags | Flag::Ready;
    }
    usesConstants = constantsSize;
    constantsLocation = constants.GetLocation();
}

void ShaderProgram::Resolve(u32 bits) {
    const Dirty dirty = static_cast<Dirty>(bits);
    if (NN_UTIL_HAS_ANY(dirty, Dirty::Create)) {
        Create();
        return;
    }
    if (NN_UTIL_HAS_ANY(dirty, Dirty::Constants)) {
        for (u32 i = 0; i < constantCount; i++) {
            ShaderLocationEntry& entry = const_cast<ShaderLocationEntry&>(pConstantOffsets[i]);
            entry.location = FindFirstConstant(*this, entry.pName);
        }
    }
    if (NN_UTIL_HAS_ANY(dirty, Dirty::UniformBlocks)) {
        UpdateLocations(*this, pUniformLocations, uniformCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pUniformBlocks, reflection.uniformBlockCount, pName);
        });
    }
    if (NN_UTIL_HAS_ANY(dirty, Dirty::Attributes)) {
        UpdateLocations(*this, pAttributeLocations, attributeCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pAttributes, reflection.attributeCount, pName);
        });
    }
    if (NN_UTIL_HAS_ANY(dirty, Dirty::Images)) {
        UpdateLocations(*this, pImageLocations, imageCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pImages, reflection.imageCount, pName);
        });
    }
    if (NN_UTIL_HAS_ANY(dirty, Dirty::StorageBlocks)) {
        UpdateLocations(*this, pStorageLocations, storageCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pStorageBlocks, reflection.storageBlockCount, pName);
        });
    }
    if (NN_UTIL_HAS_ANY(dirty, Dirty::Textures)) {
        UpdateLocations(*this, pTextureLocations, textureCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pTextures, reflection.textureCount, pName);
        });
    }
}

}  // namespace agl
