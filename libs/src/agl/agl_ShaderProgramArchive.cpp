// A binary shader archive's set-up and the programs of agl's program archive
#include "agl/agl_ShaderProgramArchive.h"

#include <cstring>

#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Atomic.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

namespace {

u32 ReadWord(const u8* p) {
    u32 value;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

// The record after one (each starts with its size)
u8* NextRecord(u8* pRecord) { return pRecord + ReadWord(pRecord); }

// A program's place in the archive's program list
struct ProgramRecord {
    static constexpr u64 SizeOffset = 0x0;
    static constexpr u64 DataSizeOffset = 0x4;   // its variation data's
    static constexpr u64 KindOffset = 0x8;       // its stages' bits
    static constexpr u64 FirstStageOffset = 0xc; // its first stage record
    static constexpr u64 DataOffset = 0x10;
};

// A program's kind bits (the program record's +8): the stages it has (bit n: stage n), and what they mean
namespace KindBit {
constexpr u32 Vertex = 1u << 0;
constexpr u32 Compute = 1u << 3;
constexpr u32 Task = 1u << 4;
constexpr u32 Mesh = 1u << 5;
constexpr u32 Stage6 = 1u << 6;
}  // namespace KindBit

// The stage record of a program's variation in stage `stage`: its index among the stage records, -1 for none
u32 FindStageRecordIndex(u32 kind, u32 firstRecord, u32 stage, u32 variation) {
    u32 inProgram;
    if ((kind & (KindBit::Compute | KindBit::Stage6)) != 0) {
        inProgram = 0;
    } else if ((kind & KindBit::Task) != 0) {
        inProgram = stage != 1 ? stage - 3 : 0;
    } else if ((kind & KindBit::Mesh) != 0) {
        inProgram = stage != 1 ? 1 : 0;
    } else if ((kind & KindBit::Vertex) != 0) {
        inProgram = stage;
    } else {
        inProgram = 0;
    }
    // (the records a variation takes)
    s32 perVariation = (kind & KindBit::Mesh) != 0 ? 2 : 1;
    if ((kind & KindBit::Vertex) != 0) perVariation = 2;
    if ((kind & (KindBit::Task | 0x4u)) != 0) perVariation = 3;
    if ((kind & KindBit::Compute) != 0) perVariation = 1;
    return firstRecord + inProgram + static_cast<u32>(perVariation) * variation;
}

// A variation's kind, written only when it differs
void SetKind(ShaderProgram& program, ShaderProgramKind kind) {
    if (program.kind != kind) program.kind = kind;
}

/// The archive's words from the file's byte order into the host's (sharcb_words_swap)
void SwapWords(u8* pWords, u32 count) {
    for (u32 i = 0; i < count; ++i) {
        const u32 value = __builtin_bswap32(ReadWord(pWords + i * sizeof(u32)));
        std::memcpy(pWords + i * sizeof(u32), &value, sizeof(value));
    }
}

/// A list's head (its second word the record count) and each record's first four words (sharcb_list_swap)
void SwapList(u8* pList) {
    constexpr u32 HeadWords = 2;
    constexpr u32 RecordWords = 4;
    SwapWords(pList, HeadWords);
    u8* pRecord = pList + HeadWords * sizeof(u32);
    for (u32 count = ReadWord(pList + 4); count != 0; --count) {
        SwapWords(pRecord, RecordWords);
        pRecord = NextRecord(pRecord);
    }
}

/// An offset in the file, in the room of a pointer, made the pointer
void RelocatePointer(u8* pPlace, u8* pBase) {
    u8* const pTarget = pBase + static_cast<s32>(ReadWord(pPlace));
    std::memcpy(pPlace, &pTarget, sizeof(pTarget));
}

/// A stage record's reflection (ShaderStageReflection, past the record's head) made pointers: its control data, its lists
/// and their entries' names, which are offsets from pNames (null: from the reflection) (sharcb_stage_relocate)
void RelocateStageRecord(u8* pRecord, u8* pNames) {
    constexpr u64 HeadSize = 0x10;
    struct ListPlace {
        u64 countOffset;   // (the list's offset follows it)
        u64 entrySize;
    };
    static constexpr ListPlace Lists[] = {
        {NN_OFFSETOF(ShaderStageReflection, uniformBlockCount), sizeof(ShaderBlockReflection)},
        {NN_OFFSETOF(ShaderStageReflection, storageBlockCount), sizeof(ShaderBlockReflection)},
        {NN_OFFSETOF(ShaderStageReflection, attributeCount), sizeof(ShaderSlotReflection)},
        {NN_OFFSETOF(ShaderStageReflection, constantCount), sizeof(ShaderSlotReflection)},
        {NN_OFFSETOF(ShaderStageReflection, textureCount), sizeof(ShaderSlotReflection)},
        {NN_OFFSETOF(ShaderStageReflection, imageCount), sizeof(ShaderSlotReflection)},
        {sizeof(ShaderStageReflection), sizeof(ShaderSlotReflection)},   // (the seventh)
    };
    u8* const pReflection = pRecord + HeadSize;
    if (pNames == nullptr) pNames = pReflection;
    RelocatePointer(pReflection + NN_OFFSETOF(ShaderStageReflection, pControl), pReflection);
    for (const ListPlace& place : Lists) {
        u8* const pCount = pReflection + place.countOffset;
        u8* const pListPlace = pCount + sizeof(u32);
        u8* pEntry;
        std::memcpy(&pEntry, pListPlace, sizeof(pEntry));
        if (pEntry == nullptr) continue;   // (no list)
        RelocatePointer(pListPlace, pReflection);
        std::memcpy(&pEntry, pListPlace, sizeof(pEntry));
        for (s32 left = static_cast<s32>(ReadWord(pCount)); left > 0; --left, pEntry += place.entrySize) RelocatePointer(pEntry, pNames);
    }
}

/// The program's constructor, which the game inlines: these members only
void ConstructProgram(ShaderProgram& program) {
    *reinterpret_cast<const void**>(&program) = engine::pShaderProgramVirtuals;
    program.pVariations = nullptr;
    program.createState.lock = 0;
    program.state.lock = 0;
    program.usesConstants = 0;
    program.constantsLocation = 0xffffffffu;
    program.flags = ShaderProgram::Flag::Tried;
    program.kind = ShaderProgramKind::kGraphics;
    program.variation = 0;
    program.attributeCount = 0;
    program.pAttributeLocations = nullptr;
    program.constantCount = 0;
    program.pConstantOffsets = nullptr;
    program.uniformCount = 0;
    program.pUniformLocations = nullptr;
    program.storageCount = 0;
    program.pStorageLocations = nullptr;
    program.textureCount = 0;
    program.pTextureLocations = nullptr;
    program.imageCount = 0;
    program.codeAddress = 0;
    program.stageMask = 0;
    program.pImageLocations = nullptr;
    program.stages[0] = {};
    program.stages[1] = {};
    program.stages[2] = {};
    std::memset(program.unkb8, 0, sizeof(program.unkb8));
}

/// An option in a program's list of them: its name past the record's head, its values' names after it
struct OptionRecord {
    static constexpr u64 NameSizeOffset = 0x4;
    static constexpr u64 ValueCountOffset = 0x8;
    static constexpr u64 NameOffset = 0x10;
};

/// The string `index` of those that begin at p; empty ones do not count
const char* FindString(const char* p, u32 index) {
    for (;; --index) {
        while (*p == '\0') ++p;
        if (index == 0) return p;
        p += std::strlen(p);
    }
}

void BuildOption(ShaderProgramOption& option, const u8* pRecord, sead::Heap* pHeap) {
    const u32 valueCount = ReadWord(pRecord + OptionRecord::ValueCountOffset);
    const char* const pName = reinterpret_cast<const char*>(pRecord + OptionRecord::NameOffset);
    const char* const pValues = pName + ReadWord(pRecord + OptionRecord::NameSizeOffset);
    option.pName = pName;
    option.pAfterValues = FindString(pValues, valueCount);
    option.stride = 1;
    if (static_cast<s32>(valueCount) <= 0) return;
    auto** ppValues = static_cast<const char**>(detail::AllocHeapMemory(pHeap, u64{valueCount} * sizeof(const char*), 8));
    if (ppValues == nullptr) return;
    for (u32 i = 0; i < valueCount; ++i) ppValues[i] = FindString(pValues, i);
    option.valueCount = valueCount;
    option.ppValues = ppValues;
}

/// A program's variations made of its option list (the count at +4, the records from +8): the options with their weights
/// in a variation's index, and a program for each variation past the first, which is the program itself
/// (shader_program_variations_build)
void BuildVariations(ShaderProgram& program, const char* pName, const u8* pOptionList, sead::Heap* pHeap) {
    auto& variations = *static_cast<ShaderProgramVariations*>(detail::AllocHeapMemory(pHeap, sizeof(ShaderProgramVariations), 8));
    variations = {};
    variations.pName = pName;
    variations.pVirtuals = engine::pShaderVariationsVirtuals;
    variations.pDefault = &program;
    program.pVariations = &variations;

    const u32 optionCount = ReadWord(pOptionList + 4);
    if (static_cast<s32>(optionCount) <= 0) return;
    auto* pOptions = static_cast<ShaderProgramOption*>(detail::AllocHeapMemory(pHeap, u64{optionCount} * sizeof(ShaderProgramOption), 8));
    if (pOptions == nullptr) engine::Fatal("agl: no memory for a shader program's options");
    const u8* pRecord = pOptionList + 8;
    for (u32 i = 0; i < optionCount; ++i) {
        pOptions[i] = {};
        BuildOption(pOptions[i], pRecord, pHeap);
        pRecord += ReadWord(pRecord);
    }
    variations.optionCount = optionCount;
    variations.pOptions = pOptions;

    s32 total = 1;
    for (u32 i = 0; i < optionCount; ++i) {
        for (u32 k = i + 1; k < optionCount; ++k) pOptions[i].stride = static_cast<u16>(pOptions[i].stride * pOptions[k].valueCount);
        total *= static_cast<s32>(pOptions[i].valueCount);
    }
    if (total <= 1) return;
    const u32 count = static_cast<u32>(total) - 1;
    auto* pPrograms = static_cast<ShaderProgram*>(detail::AllocHeapMemory(pHeap, u64{count} * sizeof(ShaderProgram), 8));
    if (pPrograms == nullptr) return;
    for (u32 i = 0; i < count; ++i) {
        ConstructProgram(pPrograms[i]);
        pPrograms[i].pVariations = &variations;
        pPrograms[i].variation = static_cast<u16>(i + 1);
    }
    variations.count = count;
    variations.pPrograms = pPrograms;
}

}  // namespace

// shader_sharcb_load
bool ResBinaryShaderArchive::SetUp(bool resolvePointers) {
    // (the host reads the code: its pool is the host's)
    engine::BeginPoolRole(engine::PoolRole::Host, "shader_sharcb_load");
    const bool result = SetUpInRole(resolvePointers);
    engine::EndPoolRole();
    return result;
}

bool ResBinaryShaderArchive::SetUpInRole(bool resolvePointers) {
    constexpr nn::gfx::NvnMemoryPoolFlags CodePoolFlags = nn::gfx::NvnMemoryPoolFlags::CpuUncached |
                                                          nn::gfx::NvnMemoryPoolFlags::GpuCached |
                                                          nn::gfx::NvnMemoryPoolFlags::ShaderCode;
    nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
    const ShaderArchiveFlag firstFlags = pData->flags;
    if (!NN_UTIL_HAS_ANY(firstFlags, ShaderArchiveFlag::Swapped)) {
        SwapWords(reinterpret_cast<u8*>(pData), ResBinaryShaderArchiveData::BodyOffset / sizeof(u32));
    }
    if (backend.MemoryPoolGetBufferAddress(&pData->nvnMemoryPool) == 0) {
        ResBinaryShaderArchiveData* pFile = pData;
        const u32 codeOffset = pFile->codeOffset;
        NvnDeviceObject* pNvnDevice = GetGraphicsDevice().pNvnDevice;
        NvnObjectStorage<NvnMemoryPoolBuilderObject, 0x100> poolBuilder;
        backend.MemoryPoolBuilderSet(&poolBuilder.object, pNvnDevice, CodePoolFlags, reinterpret_cast<u8*>(pFile) + codeOffset,
                                     u64{nn::util::AlignUp<u32>(pData->codeSize, 0x1000)});
        backend.MemoryPoolInitialize(&pFile->nvnMemoryPool, &poolBuilder.object);
        NvnObjectStorage<NvnBufferBuilderObject, 0x100> bufferBuilder;
        backend.BufferBuilderFill(&bufferBuilder.object, pNvnDevice, &pFile->nvnMemoryPool, 0, u64{nn::util::AlignUp<u32>(pData->codeSize, 0x1000)});
        backend.BufferInitialize(&pData->nvnBuffer, &bufferBuilder.object);
    }
    const ShaderArchiveFlag flags = pData->flags;
    u8* const pTable = pData->GetTable();
    ShaderArchiveFlag newFlags;
    if (!NN_UTIL_HAS_ANY(firstFlags, ShaderArchiveFlag::Swapped)) {
        SwapList(pTable);
        u8* const pFileTable = pData->GetTable();
        u8* const pPrograms = pFileTable + ReadWord(pFileTable);
        SwapList(pPrograms);
        u8* pProgram = pPrograms + 8;
        for (u32 count = ReadWord(pPrograms + 4); count != 0; --count) {
            SwapList(pProgram + ProgramRecord::DataOffset + ReadWord(pProgram + ProgramRecord::DataSizeOffset));   // (its options)
            pProgram = NextRecord(pProgram);
        }
        const bool relocate = resolvePointers && !NN_UTIL_HAS_ANY(flags, ShaderArchiveFlag::Relocated);
        if (relocate) {
            u8* pRecord = pTable + 8;
            for (u32 count = ReadWord(pTable + 4); count != 0; --count) {
                u8* const pNames = NN_UTIL_HAS_ANY(flags, ShaderArchiveFlag::NamesInBody) ? pData->GetBody() : nullptr;
                RelocateStageRecord(pRecord, pNames);
                if (count != 1) pRecord = NextRecord(pRecord);
            }
            pData->flags = pData->flags | ShaderArchiveFlag::Relocated;
        }
        newFlags = pData->flags | ShaderArchiveFlag::Swapped;
    } else {
        if (NN_UTIL_HAS_ANY(flags, ShaderArchiveFlag::Relocated)) return true;
        u8* pRecord = pTable + 8;
        const u32 count = ReadWord(pTable + 4);
        if (count != 0) {
            u8* const pNames = NN_UTIL_HAS_ANY(flags, ShaderArchiveFlag::NamesInBody) ? pData->GetBody() : nullptr;
            for (u32 left = count; left != 0; --left) {
                RelocateStageRecord(pRecord, pNames);
                pRecord = NextRecord(pRecord);
            }
        }
        newFlags = pData->flags | ShaderArchiveFlag::Relocated;
    }
    pData->flags = newFlags;
    return true;
}

__attribute__((weak)) extern const unsigned char s_ShaderProgramArchiveVirtuals[];

// shader_archive_construct
void ShaderProgramArchive::Construct() {
    constexpr s32 kHoldingHeapForNull = 0;
    auto* const pDisposer = reinterpret_cast<sead::IDisposer*>(disposer);
    sead::ConstructDisposer(pDisposer, nullptr, kHoldingHeapForNull);
    *reinterpret_cast<const void**>(pDisposer) = s_ShaderProgramArchiveVirtuals;
    binary.pData = nullptr;
    pSource = nullptr;
    programCount = 0;
    pPrograms = nullptr;
    variationCount = 0;
    reserved44 = 0;
    flags = 0;
    sourcePrograms.setBuffer(0, nullptr);
    sourceRecords.setBuffer(0, nullptr);
    sourceList68.setBuffer(0, nullptr);
    sourceList78.setBuffer(0, nullptr);
}

// sharcb_programs_build
void ShaderProgramArchive::CreateWithOption(ResBinaryShaderArchiveData* pBinary, void*, u32 createFlags,
                                            sead::Heap* pHeap) {
    constexpr u64 StageSlotOffsets[2] = {0, 0x10};   // stages[0], stages[1]
    nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
    binary.pData = pBinary;
    flags = static_cast<u16>(((createFlags >> 1) & 4u) | ((createFlags >> 2) & 1u) | (flags & 0xfffau));
    if (pBinary != nullptr) {
        binary.SetUp(true);
        u8* const pFileTable = binary.pData->GetTable();
        const u32 count = ReadWord(pFileTable + ReadWord(pFileTable) + 4);
        if (static_cast<s32>(count) > 0) {
            void* pMemory = detail::AllocHeapMemory(pHeap, static_cast<u64>(count) * sizeof(ShaderProgram), 8);
            if (pMemory != nullptr) {
                auto* pNew = static_cast<ShaderProgram*>(pMemory);
                for (u32 i = 0; i < count; ++i) ConstructProgram(pNew[i]);
                programCount = count;
                pPrograms = pNew;
            }
        }
        u8* const pTable = binary.pData->GetTable();
        u8* const pList = pTable + ReadWord(pTable);
        const u32 recordCount = ReadWord(pList + 4);
        u8* pRecord = pList + 8;
        for (u32 index = 0; index != recordCount; ++index) {
            ShaderProgram& program = pPrograms[index < programCount ? index : 0u];
            const u8* const pProgramData = pRecord + ProgramRecord::DataOffset;   // (its name, then its options)
            const u8* const pOptionList = pProgramData + ReadWord(pRecord + ProgramRecord::DataSizeOffset);
            BuildVariations(program, reinterpret_cast<const char*>(pProgramData), pOptionList, pHeap);
            if (static_cast<s32>(program.pVariations->count) >= 0) {
                for (u32 variation = 0;; ++variation) {
                    auto& target = const_cast<ShaderProgram&>(*program.pVariations->GetVariation(variation));
                    target.codeAddress = backend.BufferGetAddress(&binary.pData->nvnBuffer);
                    for (u32 stage = 0; stage != 7; ++stage) {
                        const u32 kind = ReadWord(pRecord + ProgramRecord::KindOffset);
                        if (((kind >> stage) & 1u) == 0) continue;
                        const u32 recordIndex =
                            FindStageRecordIndex(kind, ReadWord(pRecord + ProgramRecord::FirstStageOffset), stage, variation);
                        if (recordIndex == 0xffffffffu) continue;
                        u8* pStage = binary.pData->GetBody() + binary.pData->programsOffset + 8;
                        for (u32 skip = recordIndex; skip != 0; --skip) pStage = NextRecord(pStage);
                        u8* pSlot;
                        switch (stage) {
                        case 1:
                            pSlot = reinterpret_cast<u8*>(&target.stages[2]);
                            if (static_cast<u8>(target.kind) > 1) target.kind = ShaderProgramKind::kGraphics;
                            break;
                        case 0:
                        case 2:
                            SetKind(target, ShaderProgramKind::kGraphics);
                            pSlot = reinterpret_cast<u8*>(&target.stages[0]) + StageSlotOffsets[stage == 0 ? 0 : 1];
                            break;
                        case 3:
                            pSlot = reinterpret_cast<u8*>(&target.stages[0]);
                            SetKind(target, ShaderProgramKind::kCompute);
                            break;
                        case 4:
                        case 5:
                            SetKind(target, ShaderProgramKind::kMesh);
                            pSlot = reinterpret_cast<u8*>(&target.stages[0]) + StageSlotOffsets[stage == 4 ? 0 : 1];
                            break;
                        default:   // 6
                            pSlot = reinterpret_cast<u8*>(&target.stages[0]);
                            SetKind(target, ShaderProgramKind::kStage8);
                            break;
                        }
                        u8* const pReflection = pStage + 0x10;
                        std::memcpy(pSlot, &pReflection, sizeof(pReflection));
                    }
                    if (!(variation < program.pVariations->count)) break;
                }
            }
            pRecord = NextRecord(pRecord);
        }
    }
    if (s_pScratchHeap->pSourceCompile != nullptr) engine::Fatal("agl: the shaders' source compile is on");   // DEVIATION(no-shader-source-compile)
    // (every program and variation to be made, and all its locations resolved, at its first use)
    using Dirty = ShaderProgramDirty;
    constexpr u32 kCreate = nn::util::ToUnderlying(Dirty::Create);
    constexpr u32 AllLocations = nn::util::ToUnderlying(Dirty::Constants | Dirty::UniformBlocks | Dirty::Textures | Dirty::Images |
                                                     Dirty::StorageBlocks | Dirty::Attributes);
    const auto markDirty = [&](const ShaderProgram& program) {
        nn::os::AtomicRef<u32>(program.createState.lock).fetch_or(kCreate, nn::os::MemoryOrder_Relaxed);
        nn::os::AtomicRef<u32>(program.state.lock).fetch_or(AllLocations, nn::os::MemoryOrder_Relaxed);
    };
    const s32 count = static_cast<s32>(programCount);
    for (s32 i = 0; i < count; ++i) {
        const ShaderProgramVariations& variations = *pPrograms[i].pVariations;
        markDirty(*variations.pDefault);
        u32 made;
        if (static_cast<s32>(variations.count) == 0) {
            made = 1;
        } else {
            for (s32 k = 0; k < static_cast<s32>(variations.count); ++k) markDirty(variations.pPrograms[k]);
            made = pPrograms[i].pVariations->count + 1;
        }
        variationCount += made;
    }
}

// sharcb_programs_destroy
void ShaderProgramArchive::Destroy() {
    if (pSource != nullptr) engine::Fatal("agl: a shader archive with a source archive");   // DEVIATION(no-shader-source-compile)
    pSource = nullptr;
    if (pPrograms != nullptr) {
        // (the game destroys each through its virtual +0: CreateWithOption made them all agl::ShaderProgram's)
        for (s32 i = static_cast<s32>(programCount) - 1; i >= 0; --i) pPrograms[i].Destroy();
        sead::FreeOnHeap(pPrograms, nullptr);
        pPrograms = nullptr;
        programCount = 0;
    }
    if (binary.pData != nullptr) {
        nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
        backend.BufferFinalize(&binary.pData->nvnBuffer);
        backend.MemoryPoolFinalize(&binary.pData->nvnMemoryPool);
        binary.pData = nullptr;
    }
    reserved44 = 0;
}

s32 ShaderProgramArchive::FindProgram(const char* const* ppName) const {
    constexpr usize kMaxNameLength = 0x400001;   // (the game's bound on the comparison)
    const char* pName = *ppName;
    for (s32 i = 0; i < static_cast<s32>(programCount); ++i) {
        const char* pProgramName = pPrograms[i].pVariations->pName;
        if (pProgramName == pName || std::strncmp(pProgramName, pName, kMaxNameLength) == 0) return i;
    }
    return -1;
}

}  // namespace agl
