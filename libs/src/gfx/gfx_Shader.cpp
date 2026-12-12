#include "nn/gfx/gfx_Shader.h"
#include "nn/util/util_MinMax.h"

#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/util/util_ResDic.h"

namespace nn::gfx {
namespace {

// The engine's shader (nn::gfx's NVN shader) is larger than what libs' Shader names: past it, the reflection of its
// stages. Read at the engine's offsets
template <typename T>
T Read(const void* pBase, u64 offset) {
    T value;
    std::memcpy(&value, static_cast<const u8*>(pBase) + offset, sizeof(T));
    return value;
}
const u8* ReadPointer(const void* pBase, u64 offset) { return Read<const u8*>(pBase, offset); }

constexpr u64 ShaderStageReflectionsOffset = 0xd0;   // nn::gfx's reflection, one per stage
constexpr u64 ShaderNvnReflectionOffset = 0xd8;      // else the NVN compiler's

// The NVN compiler's reflection: its tables of each kind of resource
struct NvnTable {
    u64 countOffset;   // in the header
    u64 listOffset;
    u64 stride;
    u64 maskOffset;    // the stages that use it
    u64 slotOffset;    // where its slot is (+ the stage's index * 4 when isPerStage)
    bool isPerStage;
};
constexpr NvnTable NvnTables[] = {
    {0x3c, 0x40, 0x5c, 0x34, 0x30, false},   // inputs
    {0x44, 0x48, 0x5c, 0x38, 0x30, false},   // outputs
    {0x34, 0x38, 0xa4, 0x44, 0x48, true},    // samplers (the uniforms of those types)
    {0x2c, 0x30, 0x6c, 0x30, 0x34, true},    // constant buffers
    {0x4c, 0x50, 0x6c, 0x54, 0x30, true},    // storage buffers
    {0x34, 0x38, 0xa4, 0x44, 0x48, true},    // images
    {0x34, 0x38, 0xa4, 0x44, 0x48, true},
    {0x34, 0x38, 0xa4, 0x44, 0x48, true},
    {0x34, 0x38, 0xa4, 0x44, 0x48, true},
};

// Which uniforms a kind takes, by their type
bool IsUniformOfKind(s32 kind, u32 type) {
    switch (kind) {
    case 2: return type - 0x42 < 0x24 || type - 0x87 <= 3;
    case 5: return type - 0x66 <= 0x20;
    case 6: return type - 0x8c <= 0x27;
    case 7: return type == 0x8b;
    case 8: return type == 0xb6;
    default: return true;
    }
}

s32 FindNvnSlot(const u8* pReflection, ShaderStage stage, s32 kind, const char* pName) {
    if (kind < 0 || kind > 8) return -1;
    const NvnTable& table = NvnTables[kind];
    const u8* pHeader = ReadPointer(pReflection, 0x188);
    const u8* pData = ReadPointer(pReflection, 0x110) + Read<u32>(pHeader, 4);
    const char* pStrings = reinterpret_cast<const char*>(pData + Read<u32>(pHeader, 0x68));
    const u32 nvnStage = ToNvnShaderStage(stage);
    const u32 stageBit = 1u << nvnStage;
    const s32 count = Read<s32>(pHeader, table.countOffset);
    const u8* pEntry = pData + Read<u32>(pHeader, table.listOffset);
    const u64 slotOffset = table.slotOffset + (table.isPerStage ? static_cast<u64>(static_cast<s64>(static_cast<s32>(nvnStage)) * 4) : 0);
    for (s32 i = 0; i < count; ++i, pEntry += table.stride) {
        const bool isUniform = kind == 2 || kind >= 5;
        if (isUniform && (Read<u8>(pEntry, 0x74) != 0 || !IsUniformOfKind(kind, Read<u32>(pEntry, 0x28)))) continue;
        if ((Read<u32>(pEntry, table.maskOffset) & stageBit) == 0) continue;
        if (std::strncmp(pName, pStrings + Read<u32>(pEntry, 0), Read<u32>(pEntry, 4)) != 0) continue;
        const s32 slot = Read<s32>(pEntry, slotOffset);
        if (slot >= 0) return slot;
    }
    return -1;
}

s32 FindReflectionSlot(const u8* pStage, s32 kind, const char* pName) {
    // Each kind's dictionary and where its slots start in the stage's slot table (the engine's tables)
    static constexpr u64 DicOffsets[] = {0, 8, 16, 24, 32, 80};
    static constexpr u64 BaseOffsets[] = {0, 40, 44, 48, 52, 76};
    const util::ResDic* pDic = nullptr;
    s32 base = 0;
    if (kind <= 5) {
        pDic = reinterpret_cast<const util::ResDic*>(ReadPointer(pStage, DicOffsets[kind]));
        if (kind != 0) base = Read<s32>(pStage, BaseOffsets[kind]);
    } else {
        const u8* pExtra = ReadPointer(pStage, 0x58);
        if (pExtra == nullptr) return -1;
        if (kind <= 7) {
            pDic = reinterpret_cast<const util::ResDic*>(ReadPointer(pExtra, kind == 6 ? 0 : 8));
            base = Read<s32>(pExtra, kind == 6 ? 16 : 20);
        } else {
            const u8* pOther = ReadPointer(pExtra, 0x20);
            if (pOther == nullptr) return -1;
            pDic = reinterpret_cast<const util::ResDic*>(ReadPointer(pOther, 0));
            base = Read<s32>(pOther, 8);
        }
    }
    if (pDic == nullptr) return -1;
    const u32 length = pName != nullptr ? static_cast<u32>(std::strlen(pName)) : 0;
    const s32 index = pDic->FindIndex(pName, length);
    if (index < 0) return -1;
    return Read<s32>(ReadPointer(pStage, 0x38), static_cast<u64>(static_cast<s64>(base + index)) * 4);
}

}  // namespace

s32 FindInterfaceSlot(const Shader* pShader, ShaderStage stage, s32 kind, const char* pName) {
    if (const u8* pNvn = ReadPointer(pShader, ShaderNvnReflectionOffset)) return FindNvnSlot(pNvn, stage, kind, pName);
    // nn::gfx's own: the stages' reflections (8 bytes each)
    const u8* pStage = ReadPointer(ReadPointer(pShader, ShaderStageReflectionsOffset), static_cast<u64>(stage) * 8);
    if (pStage == nullptr) return -1;
    return FindReflectionSlot(pStage, kind, pName);
}

void GetWorkGroupSize(const Shader* pShader, s32* pX, s32* pY, s32* pZ) {
    if (const u8* pNvn = ReadPointer(pShader, ShaderNvnReflectionOffset)) {
        const u8* pHeader = ReadPointer(pNvn, 0x188);
        const u8* pData = ReadPointer(pNvn, 0x110) + Read<u32>(pHeader, 4) + Read<u32>(pHeader, 0x6c);
        *pX = Read<s32>(pData, 0xdc);
        *pY = Read<s32>(pData, 0xe0);
        *pZ = Read<s32>(pData, 0xe4);
        return;
    }
    const u8* pCompute = ReadPointer(ReadPointer(pShader, ShaderStageReflectionsOffset), 0x28);
    *pX = Read<s32>(pCompute, 0x40);
    *pY = Read<s32>(pCompute, 0x44);
    *pZ = Read<s32>(pCompute, 0x48);
}

ResShaderFile* ResShaderFile::ResCast(ResShaderFile* pFile) {
    if (!pFile->header.IsRelocated()) pFile->header.GetRelocationTable()->Relocate();
    return pFile;
}

// gfx_shader_binary_pool_init
void ResShaderContainer::Initialize(const Device* pDevice, MemoryPool* pMemoryPool, std::ptrdiff_t offset,
                                    std::size_t size) {
    // (the host reads the code: its pool is the host's)
    engine::BeginPoolRole(engine::PoolRole::Host, "gfx_shader_binary_pool_init");
    InitializeInRole(pDevice, pMemoryPool, offset, size);
    engine::EndPoolRole();
}

void ResShaderContainer::InitializeInRole(const Device* pDevice, MemoryPool* pMemoryPool, std::ptrdiff_t offset,
                                          std::size_t) {
    constexpr u32 ShaderCodePoolFlags = 0x64;   // (f_812c5970: CPU cached, GPU cached, shader code)
    constexpr s32 StageCount = 9;
    ResourceBackend& backend = GetResourceBackend();
    ResShaderMemoryPoolData* pData = pMemoryPoolData;
    struct {
        MemoryPoolInfoData info;
        u64 reserved18;
    } local;
    static_assert(sizeof(local) == sizeof(pData->info));   // (the game copies the 0x20 bytes)
    std::memcpy(&local, pData, sizeof(local));
    local.info.flags = ShaderCodePoolFlags;
    u64 poolAddress;
    if (pMemoryPool == nullptr) {
        MemoryPool* pOwnPool = pData->pMemoryPool;
        pOwnPool->Init(pDevice, local.info);
        pData->pCurrentMemoryPool = pOwnPool;
        poolAddress = backend.MemoryPoolGetBufferAddress(pOwnPool->GetHandle());
    } else {
        pData->pCurrentMemoryPool = pMemoryPool;
        u64 memory;
        std::memcpy(&memory, pData->info + 8, sizeof(memory));
        poolAddress = static_cast<u64>(offset - reinterpret_cast<std::intptr_t>(this)) + memory +
                      backend.MemoryPoolGetBufferAddress(pMemoryPool->GetHandle());
    }
    for (s32 i = 0; i < variationCount; ++i) {
        // (the variation's binary program: the first of nn::gfx's program members, read at each variation)
        const u8* pVariation = reinterpret_cast<const u8*>(pVariations) + static_cast<u64>(i) * sizeof(ResShaderVariation);
        ResShaderProgram* pProgram;
        std::memcpy(&pProgram, pVariation + engine::pGfxVariationProgramOffsets[0], sizeof(pProgram));
        if (pProgram == nullptr) continue;
        for (s32 stage = 0; stage < StageCount; ++stage) {
            ResShaderCode* pCode = pProgram->pCodes[stage];
            if (pCode == nullptr) continue;
            pCode->codeAddress = pCode->codeSize != 0
                                     ? poolAddress - reinterpret_cast<u64>(local.info.pMemory) + reinterpret_cast<u64>(pCode->pCode)
                                     : 0;
        }
    }
    unk14 = 0;
}

void ResShaderContainer::Finalize(const Device*) {
    ResShaderMemoryPoolData* pData = pMemoryPoolData;
    if (pData->pCurrentMemoryPool == pData->pMemoryPool) pData->pCurrentMemoryPool->Finalize();
    pData->pCurrentMemoryPool = nullptr;
}

// gfx_shader_finalize
void FinalizeShader(Shader* pShader, const Device*) {
    ResourceBackend& backend = GetResourceBackend();
    if (pShader->m_StageBits != Shader::StageBits_ShaderData) {
        backend.ProgramFinalize(const_cast<void*>(pShader->m_pProgram));
        pShader->m_pProgram = nullptr;
    }
    OnlineCompiledShader* pCompiled = pShader->m_pOnlineCompiled;
    pShader->m_StageBits = 0;
    if (pCompiled != nullptr) {
        if (pCompiled->pMemory != nullptr) {
            backend.MemoryPoolFinalize(pCompiled->nvnMemoryPool);
            engine::heap_free(pCompiled->pMemory);
            pCompiled->pMemory = nullptr;
            pCompiled->pAlignedMemory = nullptr;
        }
        if (pCompiled->pOutput != nullptr) {
            engine::heap_free(pCompiled->pOutput);
            pCompiled->pOutput = nullptr;
        }
        pCompiled->pComputeSection = nullptr;
        engine::heap_free(pShader->m_pOnlineCompiled);
        pShader->m_pOnlineCompiled = nullptr;
    }
    pShader->m_State = 0;
}

u32 GetMaxRecommendedScratchMemorySize(const Device* pDevice, ResShaderFile* const* ppFiles, s32 count) {
    if (count < 1) return 0;
    u32 recommended = 0;
    u32 perWarp = 0;
    for (s32 i = 0; i < count; ++i) {
        const ResShaderContainer* pContainer = ppFiles[i]->GetContainer();
        if (pContainer == nullptr) continue;
        for (s32 j = 0; j < pContainer->variationCount; ++j) {
            const ResShaderProgram* pProgram = pContainer->pVariations[j].pPrograms[0];
            if (pProgram == nullptr) continue;
            for (const ResShaderCode* pCode : pProgram->pCodes) {
                if (pCode == nullptr) continue;
                recommended = nn::util::Max(recommended, pCode->scratchMemoryRecommended);
                perWarp = nn::util::Max(perWarp, pCode->scratchMemoryPerWarp);
            }
        }
    }
    constexpr u32 DeviceInfo_ScratchMemoryScaleFactorMinimum = 0x18;
    constexpr u32 DeviceInfo_ScratchMemoryGranularity = 0x1a;
    ResourceBackend& backend = GetResourceBackend();
    if (recommended == 0) {
        if (perWarp == 0) return 0;
        recommended = backend.GetDeviceInteger(pDevice, DeviceInfo_ScratchMemoryScaleFactorMinimum) * perWarp;
    }
    const u32 granularity = backend.GetDeviceInteger(pDevice, DeviceInfo_ScratchMemoryGranularity);
    return granularity != 0 ? (granularity + recommended - 1) / granularity * granularity : 0;
}

}  // namespace nn::gfx
