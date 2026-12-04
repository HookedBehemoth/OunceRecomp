// How a program is made and its locations are found
#include "agl/agl_DirtyWord.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_ShaderReflection.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nvn/nvn_Procs.h"

namespace agl {

namespace {

constexpr s32 kMaxShaders = 7;
constexpr const char* kGlobalParams = "globalParams";

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

/// An NVNshaderData
struct ShaderData {
    u64 code = 0;
    const void* pControl = nullptr;
};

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
u32 FindFirstSlot38(ShaderProgram& program, const char* pName) {
    for (s32 stage = 0; stage < StageCount; stage++) {
        ResolveWhenDirty(program);
        if ((StageBits[stage] & program.stageMask) == 0) continue;
        const ShaderStageReflection* pReflection = GetReflection(program, stage);
        if (pReflection == nullptr) continue;
        const ShaderSlotReflection* pEntry = FindEntry(pReflection->pSlots38, pReflection->slots38Count, pName);
        if (pEntry != nullptr) return static_cast<u32>(pEntry->slot);
    }
    return LocationWord::kNone;
}

const ShaderBlockReflection* FindConstants(const ShaderStageReflection& reflection) {
    const char* pName = static_cast<const char*>(engine::GetAddresses().pConstantsBlockName);
    const ShaderBlockReflection* pBlock = FindEntry(reflection.pUniformBlocks, reflection.uniformBlockCount, pName);
    if (pBlock != nullptr) return pBlock;
    return FindEntry(reflection.pUniformBlocks, reflection.uniformBlockCount, kGlobalParams);
}

}  // namespace

void ShaderProgram::Create() {
    const bool wasReady = (flags & Flag_Ready) != 0;
    flags |= Flag_Tried;
    if (wasReady) {
        const engine::Calls& calls = engine::GetCalls();
        nn::os::MutexType& mutex = GetRenderManager().programMutex;
        engine::LockMutex(&mutex);
        calls.program_shaders_select(this);
        engine::UnlockMutex(&mutex);
    }
    if (kind == ShaderProgramKind::kStage8 && stages[0].pReflection != nullptr) {
        constexpr s32 Stage8 = 6;
        stageMask = StageBits[Stage8];
        return;
    }
    if (wasReady) {
        Nvn().ProgramFinalize(nvnProgram);
        flags &= static_cast<u8>(~Flag_Ready);
    }
    Nvn().ProgramInitialize(nvnProgram, GetGraphicsDevice().pNvnDevice);

    ShaderData shaders[kMaxShaders];
    s32 count = 0;
    u16 madeStages = 0;
    u32 constantsSize = 0;
    LocationBuilder constants;
    for (s32 stage = 0; stage < StageCount; stage++) {
        const ShaderStageReflection* pReflection = GetReflection(*this, stage);
        if (pReflection == nullptr) continue;
        ShaderData& shader = shaders[count < kMaxShaders ? count : 0];
        shader.code = codeAddress + pReflection->codeOffset;
        shader.pControl = pReflection->pControl;
        count++;
        madeStages |= StageBits[stage];
        const ShaderBlockReflection* pConstants = FindConstants(*pReflection);
        if (pConstants == nullptr) continue;
        constantsSize = pConstants->size;
        constants.Add(stage, pConstants->slot);
    }
    if (Nvn().ProgramSetShaders(nvnProgram, count, shaders) != 0) {
        stageMask = madeStages;
        flags |= Flag_Ready;
    }
    usesConstants = constantsSize;
    constantsLocation = constants.GetLocation();
}

void ShaderProgram::Resolve(u32 dirty) {
    if ((dirty & Dirty_Create) != 0) {
        Create();
        return;
    }
    if ((dirty & Dirty_Slots38) != 0) {
        for (u32 i = 0; i < slots38Count; i++) {
            ShaderLocationEntry& entry = const_cast<ShaderLocationEntry&>(pSlots38[i]);
            entry.location = FindFirstSlot38(*this, entry.pName);
        }
    }
    if ((dirty & Dirty_UniformBlocks) != 0) {
        UpdateLocations(*this, pUniformLocations, uniformCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pUniformBlocks, reflection.uniformBlockCount, pName);
        });
    }
    if ((dirty & Dirty_Slots2c) != 0) {
        UpdateLocations(*this, pSlots2c, slots2cCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pSlots2c, reflection.slots2cCount, pName);
        });
    }
    if ((dirty & Dirty_Slots50) != 0) {
        UpdateLocations(*this, pSlots50, slots50Count, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pSlots50, reflection.slots50Count, pName);
        });
    }
    if ((dirty & Dirty_StorageBlocks) != 0) {
        UpdateLocations(*this, pStorageLocations, storageCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pStorageBlocks, reflection.storageBlockCount, pName);
        });
    }
    if ((dirty & Dirty_Textures) != 0) {
        UpdateLocations(*this, pTextureLocations, textureCount, [](const ShaderStageReflection& reflection, const char* pName) {
            return FindSlot(reflection.pTextures, reflection.textureCount, pName);
        });
    }
}

}  // namespace agl
