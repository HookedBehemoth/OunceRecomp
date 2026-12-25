#include "nn/gfx/gfx_Shader.h"
#include "nn/util/util_MinMax.h"

#include <atomic>
#include <cstdint>
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gpu_object_api.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/util/util_ResDic.h"
#include "nn/util/util_BitUtil.h"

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

constexpr s32 StageCount = 9;
constexpr u32 ShaderCodePoolFlags = 0x64;   // (f_812c5970: CPU cached, GPU cached, shader code)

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
    const u32 programStage = nn::util::ToUnderlying(ToProgramStage(stage));
    const u32 stageBit = 1u << programStage;
    const s32 count = Read<s32>(pHeader, table.countOffset);
    const u8* pEntry = pData + Read<u32>(pHeader, table.listOffset);
    const u64 slotOffset = table.slotOffset + (table.isPerStage ? static_cast<u64>(static_cast<s64>(static_cast<s32>(programStage)) * 4) : 0);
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

// gfx_shader_initialize's steps (a friend of Shader's)
struct ShaderBuilder {
    // The stage bits of a shader that is not separable: the compute stage's, else every graphics stage's
    static constexpr u32 StageBits_Compute = 0x20;
    static constexpr u32 StageBits_Graphics = 0xdf;
    static constexpr u8 Flag_Clear = 1u << 2;   // cleared once the shader is made
    // The device's integers the compile reads (NVN's device info): the GPU code versions GLSLC must lie between, a
    // value for GLSLC's options, and the code pool's padding
    static constexpr u32 DeviceInfo_GpuCodeMinMajor = 0x2f;
    static constexpr u32 DeviceInfo_GpuCodeMaxMajor = 0x2e;
    static constexpr u32 DeviceInfo_GpuCodeMinMinor = 0x31;
    static constexpr u32 DeviceInfo_GpuCodeMaxMinor = 0x30;
    static constexpr u32 DeviceInfo_GlslcOption = 0x7d;
    static constexpr u32 DeviceInfo_CodePadding = 0x4e;
    // GLSLC's option flags as gfx_shader_initialize sets them: bit 0 the program's separation, 0x2214 always, bit 17
    // (f_812c5980: 1), bit 63 a separable program's stage-6 code
    static constexpr u64 OptionFlags_Kept = ~0x1ffffull;
    static constexpr u64 OptionFlags_Always = 0x2214;
    static constexpr u64 OptionFlags_Bit17Mask = ~0x60000ull;
    static constexpr u64 OptionFlags_Bit17 = 0x20000;
    static constexpr u64 OptionFlags_Stage6 = 1ull << 63;
    // A stage-6 code's kind for GLSLC by the program's stage6Kind (f_812c3ad0's table)
    static constexpr u32 Stage6Kinds[8] = {0, 0, 1, 2, 3, 4, 5, 0};
    static constexpr u32 NvnStage_Stage6 = 8;
    static constexpr s32 MaxCompiledStages = 6;

    // Where a decomposed code's parts go in its control section: the part (ResShaderDecomposedCode::pParts), the words of
    // the header part that hold its offset and its size, in the order the game copies them
    struct PartPlace {
        s32 part;
        u32 offsetWord;
        u32 sizeWord;
    };
    static constexpr PartPlace PartPlaces[] = {
        {0, 0x14, 0x18}, {3, 0x20, 0x1c}, {1, 0x6f0, 0x6f4}, {2, 0x7c8, 0x7cc}, {4, 0x7e8, 0x7ec},
    };

    static void StoreWord(Shader* pShader, u64 offset, u64 value) {
        std::memcpy(reinterpret_cast<u8*>(&pShader->m_Program) + offset, &value, sizeof(value));
    }
    static s64 ReadHeaderWord(const u8* pHeader, u32 offset) { return Read<s32>(pHeader, offset); }

    static s32 Initialize(Shader* pShader, const Device* pDevice, const ResShaderProgram* pProgram) {
        ResourceBackend& backend = GetResourceBackend();
        pShader->m_pProgram = &pShader->m_Program;
        // (no program until one is made: a set-up that fails is finalized all the same. What the room holds is not a program:
        // the game sets a shader up when its file is loaded, or once when it is first used, and g3d_shader_archive_setup, which
        // tries a file's first program, ends it at once, before the file's programs are marked for that)
        StoreWord(pShader, 0x00, 0);
        pShader->m_Flags = pProgram->flags;
        if (pProgram->codeType != ResShaderProgram::CodeType_Binary) {
            if (pProgram->codeType != ResShaderProgram::CodeType_Source) return 1;
            return Compile(pShader, pDevice, pProgram);
        }
        if (pProgram->pCodes[ShaderStage_Stage8] != nullptr) {
            // (a stage-6 code: its shader data stands in place of a program)
            pShader->m_pProgram = nullptr;
            const u8 flags = pProgram->flags;
            const ResShaderCode* pCode = pProgram->pCodes[ShaderStage_Stage8];
            if ((flags & ResShaderProgram::Flag_Decomposed) == 0) {
                if (pCode != nullptr) {
                    pShader->m_pProgram = &pShader->m_Program;
                    StoreWord(pShader, 0x00, pCode->codeAddress);
                    StoreWord(pShader, 0x18, 0);
                    StoreWord(pShader, 0x20, 0);
                    StoreWord(pShader, 0x08, reinterpret_cast<u64>(pCode->pControl));
                    StoreWord(pShader, 0x10, 0);
                }
            } else {
                if (pCode != nullptr) {
                    pShader->m_pProgram = &pShader->m_Program;
                    StoreWord(pShader, 0x00, pCode->codeAddress);
                    StoreWord(pShader, 0x08, reinterpret_cast<u64>(pCode->pControl));
                    StoreWord(pShader, 0x10, pCode->unk30);
                }
                pShader->m_pReflection = pProgram->pReflection;
            }
            return Finish(pShader, pProgram);
        }
        if ((pProgram->flags & ResShaderProgram::Flag_Decomposed) == 0) {
            ShaderStageCode shaders[StageCount] = {};
            s32 count = 0;
            for (s32 stage = 0; stage < StageCount; ++stage) {
                const ResShaderCode* pCode = pProgram->pCodes[stage];
                if (pCode == nullptr) continue;
                shaders[count++] = {pCode->codeAddress, pCode->pControl};
            }
            if (!pShader->m_Program.Create(count, shaders)) return 3;
            return Finish(pShader, pProgram);
        }
        ShaderStageCode shaders[StageCount] = {};
        s32 count = 0;
        for (s32 stage = 0; stage < StageCount; ++stage) {
            const ResShaderCode* pCode = pProgram->pCodes[stage];
            if (pCode == nullptr) continue;
            u8* pControl = static_cast<u8*>(const_cast<void*>(pCode->pControl));
            shaders[count++] = {pCode->codeAddress, pControl};   // (its third word, +0x30, was 0 in every file seen: nothing takes it)
            const auto* pParts = static_cast<const ResShaderDecomposedCode*>(pCode->pDecomposed);
            if (pParts == nullptr) continue;
            // (the control section's parts copied together in place)
            const u8* pHeader = pParts->pHeader;
            std::memcpy(pControl, pHeader, static_cast<usize>(ReadHeaderWord(pHeader, 0x14)));
            for (const PartPlace& place : PartPlaces) {
                const void* pPart = pParts->pParts[place.part];
                if (pPart == nullptr) continue;
                std::memcpy(pControl + ReadHeaderWord(pHeader, place.offsetWord), pPart,
                            static_cast<usize>(ReadHeaderWord(pHeader, place.sizeWord)));
            }
        }
        if (!pShader->m_Program.Create(count, shaders)) return 3;
        if ((pProgram->flags & ResShaderProgram::Flag_Decomposed) != 0) pShader->m_pReflection = pProgram->pReflection;
        return Finish(pShader, pProgram);
    }

    static s32 Finish(Shader* pShader, const ResShaderProgram* pProgram) {
        if ((pProgram->flags & ResShaderProgram::Flag_Separation) == 0) {
            pShader->m_StageBits = pProgram->pCodes[ShaderStage_Compute] != nullptr ? StageBits_Compute : StageBits_Graphics;
        }
        if (pProgram->pCodes[ShaderStage_Stage8] != nullptr) pShader->m_StageBits = Shader::StageBits_ShaderData;
        pShader->m_Flags = static_cast<u8>(pShader->m_Flags & ~Flag_Clear);
        pShader->m_State = 1;
        return 0;
    }

    // The source path: GLSLC compiles the stages under the compile's lock, the output's code goes into a pool of its own
    static s32 Compile(Shader* pShader, const Device* pDevice, const ResShaderProgram* pProgram) {
        using namespace detail;
        ResourceBackend& backend = GetResourceBackend();
        NvnDeviceObject* pNvnDevice = pDevice->pNvnDevice;
        // (the lock, a function's static: its destructor registered once)
        const u8 guard = std::atomic_ref<u8>(*reinterpret_cast<u8*>(&s_ShaderCompileMutexGuard)).load(std::memory_order_acquire);
        if ((guard & 1) == 0 && engine::cxa_guard_acquire(&s_ShaderCompileMutexGuard) != 0) {
            engine::cxa_atexit(engine::addresses.pShaderCompileMutexFinalize, &s_ShaderCompileMutex, engine::pDsoHandle);
            engine::cxa_guard_release(&s_ShaderCompileMutexGuard);
        }
        os::LockMutex(&s_ShaderCompileMutex);
        // (f_812c5a30: the table is loaded when its first proc is set)
        if (GetGlslcProcs()->unk00 == engine::GuestCode{}) LoadGlslcProcs(GetGlslcProcs());
        const GlslcVersion version = CallGlslcGetVersion(GetGlslcProcs()->getVersion);
        s32 minMajor = 0;
        s32 maxMajor = 0;
        s32 minMinor = 0;
        s32 maxMinor = 0;
        backend.NvnDeviceGetInteger(pNvnDevice, DeviceInfo_GpuCodeMinMajor, &minMajor);
        backend.NvnDeviceGetInteger(pNvnDevice, DeviceInfo_GpuCodeMaxMajor, &maxMajor);
        backend.NvnDeviceGetInteger(pNvnDevice, DeviceInfo_GpuCodeMinMinor, &minMinor);
        backend.NvnDeviceGetInteger(pNvnDevice, DeviceInfo_GpuCodeMaxMinor, &maxMinor);
        const s32 major = static_cast<s32>(version.gpuCodeMajor);
        const s32 minor = static_cast<s32>(version.gpuCodeMinor);
        if (major < minMajor || (major == minMajor && minor < minMinor) || major > maxMajor ||
            (major == maxMajor && minor > maxMinor)) {
            os::UnlockMutex(&s_ShaderCompileMutex);
            return 3;
        }
        GlslcCompileObject object;
        std::memset(&object, 0, sizeof(object));
        if (CallGlslc(GetGlslcProcs()->initialize, &object) == 0 ||
            object.initStatus != GlslcCompileObject::InitStatus_Success) {
            os::UnlockMutex(&s_ShaderCompileMutex);
            return 3;
        }
        s32 optionValue = 0;
        backend.NvnDeviceGetInteger(pNvnDevice, DeviceInfo_GlslcOption, &optionValue);
        const GlslcOptions defaults = CallGlslcGetDefaultOptions(GetGlslcProcs()->getDefaultOptions);
        std::memcpy(&object.options, &defaults, sizeof(defaults));
        object.options.flags =
            (object.options.flags & OptionFlags_Kept) | (pProgram->flags & ResShaderProgram::Flag_Separation) | OptionFlags_Always;
        const u64 flags = (object.options.flags & OptionFlags_Bit17Mask) | OptionFlags_Bit17;
        object.options.flags = flags;
        u64 stage6Flag = 0;
        if ((pProgram->flags & ResShaderProgram::Flag_Separation) != 0 && pProgram->pCodes[ShaderStage_Stage8] != nullptr) {
            stage6Flag = OptionFlags_Stage6;
        }
        GameString sources[MaxCompiledStages] = {};
        const char* pSources[MaxCompiledStages] = {};
        u32 nvnStages[MaxCompiledStages] = {};
        u32 stage6Kind = 0;
        object.options.unk30 = 0;
        object.options.unk28 = 0;
        object.options.unk58 = 0;
        object.options.unk00 = 0;
        object.options.flags = (flags & ~OptionFlags_Stage6) | stage6Flag;
        object.options.unk60 = 0;
        object.input.ppSources = pSources;
        object.input.pStages = nvnStages;
        object.input.pStage6Kind = nullptr;
        object.input.unk40 = 0;
        object.input.count = 0;
        object.options.unkA0 = optionValue;
        for (s32 stage = 0; stage < StageCount; ++stage) {
            const ResShaderCode* pCode = pProgram->pCodes[stage];
            if (pCode == nullptr) continue;
            // (a source code: its +0x08 the text, its +0x00 word the length)
            AssignString(&sources[object.input.count], static_cast<const char*>(pCode->pControl),
                         static_cast<u32>(pCode->codeAddress));
            const u32 index = object.input.count;
            pSources[index] = sources[index].CStr();
            if (stage == ShaderStage_Stage8) {
                nvnStages[index] = NvnStage_Stage6;
                stage6Kind = Stage6Kinds[pProgram->stage6Kind];
                object.input.pStage6Kind = &stage6Kind;
            } else {
                nvnStages[object.input.count] = nn::util::ToUnderlying(ToProgramStage(static_cast<ShaderStage>(stage)));
            }
            object.input.count = object.input.count + 1;
        }
        const u8 compiled = CallGlslc(GetGlslcProcs()->compile, &object);
        const GlslcResults* pResults = object.pLastResults;
        const GlslcCompilationStatus* pStatus = pResults->pStatus;
        s32 result = 3;
        if (compiled != 0 && pStatus->allocationError == 0 && pStatus->success != 0) {
            result = MakeCompiledCode(pShader, pNvnDevice, pResults->pOutput);
        }
        for (s32 i = MaxCompiledStages - 1; i >= 0; --i) {
            if (sources[i].IsLong()) engine::heap_delete(sources[i].pData, sources[i].capacity & ~1ull);
        }
        CallGlslcFinalize(GetGlslcProcs()->finalize, &object);
        if (result != 0) {
            os::UnlockMutex(&s_ShaderCompileMutex);
            return result;
        }
        OnlineCompiledShader* pCompiled = pShader->m_pOnlineCompiled;
        const s32 count = pCompiled->stageCount;
        if (pProgram->pCodes[ShaderStage_Stage8] != nullptr) {
            pShader->m_pProgram = &pShader->m_Program;
            StoreWord(pShader, 0x00, pCompiled->stages[0].codeAddress);
            StoreWord(pShader, 0x08, reinterpret_cast<u64>(pCompiled->stages[0].pControl));
            StoreWord(pShader, 0x10, 0);
        } else {
            if (!pShader->m_Program.Create(count, pCompiled->stages)) {
                os::UnlockMutex(&s_ShaderCompileMutex);
                return 3;
            }
        }
        os::UnlockMutex(&s_ShaderCompileMutex);
        return Finish(pShader, pProgram);
    }

    // The compiled output kept (OnlineCompiledShader at the shader's +0xd8): a copy of it, its stages' code in a pool of
    // its own (flags 0x64), each stage's code address and control section. 0, or 3 when memory ran out
    static s32 MakeCompiledCode(Shader* pShader, NvnDeviceObject* pNvnDevice, const detail::GlslcOutput* pSource) {
        using namespace detail;
        ResourceBackend& backend = GetResourceBackend();
        auto* pCompiled = static_cast<OnlineCompiledShader*>(engine::heap_malloc(sizeof(OnlineCompiledShader)));
        pShader->m_pOnlineCompiled = pCompiled;
        pCompiled->pAlignedMemory = nullptr;
        pCompiled->pOutput = nullptr;
        void* pOutputCopy = engine::heap_malloc(pSource->size);
        pCompiled->pOutput = pOutputCopy;
        if (pOutputCopy == nullptr) return 3;
        std::memcpy(pOutputCopy, pSource, pSource->size);
        const auto* pOutput = static_cast<const GlslcOutput*>(pOutputCopy);
        const u8* pCodes[MaxCompiledStages] = {};
        u64 codeSizes[MaxCompiledStages] = {};
        pCompiled->stageCount = 0;
        pCompiled->scratchMemory = 0;
        u64 total = 0xfff;
        if (pOutput->sectionCount >= 1) {
            u64 codeSize = 0;
            s32 count = 0;
            for (s64 i = 0; i < pOutput->sectionCount; ++i) {
                const GlslcSection& section = pOutput->sections[i];
                if (section.type == GlslcSection::Type_Reflection) {
                    pCompiled->pReflectionSection = &section;
                } else if (section.type == GlslcSection::Type_GpuCode) {
                    codeSizes[count] = section.codeSize;
                    codeSize = nn::util::AlignUp(codeSize + section.codeSize, 0x100);
                    const u8* pData = static_cast<const u8*>(pOutputCopy) + section.dataOffset;
                    pCodes[count] = pData + section.codeOffset;
                    pCompiled->stages[count].pControl = pData + section.controlOffset;
                    ++count;
                    pCompiled->stageCount = count;
                    pCompiled->scratchMemory = nn::util::Max<u64>(pCompiled->scratchMemory, section.scratchMemory);
                }
            }
            total = codeSize + 0xfff;
        }
        s32 padding = 0;
        backend.NvnDeviceGetInteger(pNvnDevice, DeviceInfo_CodePadding, &padding);
        const u64 size = nn::util::AlignDown(total + static_cast<u64>(static_cast<s64>(padding)), 0x1000);
        void* pMemory = engine::heap_malloc(size + 0x1000);
        pCompiled->pMemory = pMemory;
        if (pMemory == nullptr) return 3;
        u8* pAligned = nn::util::AlignUp(static_cast<u8*>(pMemory), 0x1000);
        pCompiled->pAlignedMemory = pAligned;
        u8* pDestination = pAligned;
        for (s64 i = 0; i < pCompiled->stageCount; ++i) {
            std::memcpy(pDestination, pCodes[i], codeSizes[i]);
            pDestination = reinterpret_cast<u8*>((reinterpret_cast<std::uintptr_t>(pDestination) + codeSizes[i] + 0xff) &
                                                 ~std::uintptr_t{0xff});
        }
        NvnMemoryPoolBuilderObject builder = {};
        backend.MemoryPoolBuilderSetDevice(&builder, pNvnDevice);
        backend.MemoryPoolBuilderSetDefaults(&builder);
        backend.MemoryPoolBuilderSetFlags(&builder, static_cast<nvn::MemoryPoolFlags>(ShaderCodePoolFlags));
        backend.MemoryPoolBuilderSetStorage(&builder, pCompiled->pAlignedMemory, size);
        // (the host reads the code: its pool is the host's)
        engine::BeginPoolRole(engine::PoolRole::Host, "gfx_shader_initialize");
        backend.MemoryPoolInitialize(&pCompiled->nvnMemoryPool, &builder);
        engine::EndPoolRole();
        const u64 address = backend.MemoryPoolGetBufferAddress(&pCompiled->nvnMemoryPool);
        u64 offset = 0;
        for (s64 i = 0; i < pCompiled->stageCount; ++i) {
            pCompiled->stages[i].codeAddress = offset + address;
            offset = nn::util::AlignUp(codeSizes[i] + offset, 0x100);
        }
        return 0;
    }
};

bool Program::Create(s32 count, const ShaderStageCode* pStages) {
    m_pProgram = vk::CreateProgram(count, pStages);
    return m_pProgram != nullptr;
}

void Program::Destroy() {
    vk::ReleaseProgram(m_pProgram);
    m_pProgram = nullptr;
}

// gfx_shader_initialize
s32 InitializeShader(Shader* pShader, const Device* pDevice, const ResShaderProgram* pProgram) {
    return ShaderBuilder::Initialize(pShader, pDevice, pProgram);
}

// gfx_shader_finalize
void FinalizeShader(Shader* pShader, const Device*) {
    ResourceBackend& backend = GetResourceBackend();
    if (pShader->m_StageBits != Shader::StageBits_ShaderData) {
        if (pShader->m_pProgram != nullptr) const_cast<Program*>(pShader->m_pProgram)->Destroy();
        pShader->m_pProgram = nullptr;
    } else {
        ShaderBuilder::StoreWord(pShader, 0x00, 0);   // (the shader data's code address: no program for a second finalize)
    }
    OnlineCompiledShader* pCompiled = pShader->m_pOnlineCompiled;
    pShader->m_StageBits = 0;
    if (pCompiled != nullptr) {
        if (pCompiled->pMemory != nullptr) {
            backend.MemoryPoolFinalize(&pCompiled->nvnMemoryPool);
            engine::heap_free(pCompiled->pMemory);
            pCompiled->pMemory = nullptr;
            pCompiled->pAlignedMemory = nullptr;
        }
        if (pCompiled->pOutput != nullptr) {
            engine::heap_free(pCompiled->pOutput);
            pCompiled->pOutput = nullptr;
        }
        pCompiled->pReflectionSection = nullptr;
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
    return granularity != 0 ? nn::util::AlignUpToMultiple(recommended, granularity) : 0;
}

}  // namespace nn::gfx
