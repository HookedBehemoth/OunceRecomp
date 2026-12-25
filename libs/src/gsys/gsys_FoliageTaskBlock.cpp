// The foliage load's GPU blocks: the unit records' task blocks (filled from the placement files), the grids' blocks,
// the draw lists' indirect arguments, the mesh placements' results and the gather lists' counters
#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr s32 kAllocAlignment = 8;
constexpr u8 kWordType = 2;      // a u32 member
constexpr u8 kRawType = 0x14;    // raw words
constexpr u32 kAddressWords = 2;   // a GPU address

// A task block's members
namespace TaskMember {
constexpr s32 Count = 0;           // the units
constexpr s32 Version2 = 1;        // 1: the file has the per-unit words and bytes
constexpr s32 KindCapacity = 2;    // 0x200
constexpr s32 UnitCapacity = 3;
constexpr s32 WordsAndBytes = 4;   // the per-unit words, then bytes
constexpr s32 KindIds = 5;         // the parameter id of each kind the file names
constexpr s32 Units = 6;           // 0x40 bytes a unit
constexpr s32 UnitWords = 7;
constexpr s32 ExtraWords = 8;
constexpr s32 ExtraBytes = 9;
constexpr u32 MemberCount = 10;
}  // namespace TaskMember

constexpr u32 kDynamicUnitCount = 0x400;
constexpr u32 kKindCapacity = 0x200;
constexpr u32 kUnitBytes = 0x40;
constexpr u32 kKindNameBytes = 0x100;   // a kind's record in the file: a byte, then its name
constexpr u32 kKindLimit = 0x200;
constexpr u32 kPlacementCountMembers = 3;
constexpr u32 kPlacementListCapacity = 0x6400;
constexpr u32 kGatherCounterMembers[] = {0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11};

// The placement file's header (words)
struct PlacementFileHeader {
    u32 kindCount;      // +0x00
    u32 unitCount;      // +0x04
    u32 version;        // +0x08
    u32 unk0c;
    u32 extraBytes;     // +0x10: version 2's
    u32 extraWords;     // +0x14
};
constexpr u32 kHeaderBytesV1 = 0x10;
constexpr u32 kHeaderBytesV2 = 0x20;

bool IsPacked(const agl::UniformBlock& block) {
    return (block.GetLayoutFlags() & agl::UniformBlock::LayoutFlag_Std430) != 0;
}

/// A u32 member as the engine adds it inline: a single word, else an array of words (each padded to a vec4 unless
/// the block packs its arrays)
void AddWordMember(agl::UniformBlock& block, u32 count) {
    const u32 words = count == 1 || IsPacked(block) ? 1u : 4u;
    block.AddMember(count, words, kWordType, words * sizeof(u32));
}

/// The layout for one member, as the engine declares it inline: the layout, then its member's table
void DeclareOneMember(agl::UniformBlock& block, sead::Heap* pHeap) {
    auto* pLayout = static_cast<agl::UniformBlockLayout*>(
        engine::heap_alloc(sizeof(agl::UniformBlockLayout), pHeap, kAllocAlignment));
    block.SetLayout(pLayout);
    pLayout->pMembers = static_cast<agl::UniformBlockMember*>(
        engine::heap_alloc(sizeof(agl::UniformBlockMember), pHeap, kAllocAlignment));
    pLayout->memberCapacity = 1;
    pLayout->memberCount = 0;
    block.SetSize(0);
    block.SetLayoutFlags(block.GetLayoutFlags() | agl::UniformBlock::LayoutFlag_OwnsLayout);
}

/// count storage blocks of the engine's, from the heap (null when it has no room)
agl::ShaderStorageBlock* AllocStorageBlocks(sead::Heap* pHeap, u32 count) {
    auto* pBlocks = static_cast<agl::ShaderStorageBlock*>(
        engine::heap_alloc(static_cast<u64>(count) * sizeof(agl::ShaderStorageBlock), pHeap, kAllocAlignment));
    if (pBlocks == nullptr) return nullptr;
    for (u32 i = 0; i < count; i++) pBlocks[i].ConstructOfGame();
    return pBlocks;
}

/// A ring of one block: its block made and set
void MakeOneBlockList(StorageBlockList& list, sead::Heap* pHeap) {
    list.unk08 = (list.unk08 & ~3u) | 1u;
    list.bufferCount = 1;
    list.currentIndex = 0;
    if (agl::ShaderStorageBlock* pBlock = AllocStorageBlocks(pHeap, 1)) {
        list.blockCount = 1;
        list.pBlocks = pBlock;
    }
}

/// The other blocks of a ring take the first's layout, each with its own memory
void AllocateOtherBlocks(const StorageBlockList& list, sead::Heap* pHeap) {
    for (u32 i = 1; i < list.bufferCount; i++) {
        agl::ShaderStorageBlock& block = list.pBlocks[i < list.blockCount ? i : 0u];
        block.ShareLayout(list.pBlocks[0]);
        block.AllocateMemoryOfGame(pHeap, 1, 1);
    }
}

void WriteWord(u8* pDst, u32 value) {
    nn::util::CopyMemory(pDst, &value, sizeof(value));
}

/// count words into a member's elements from the first, at its stride
void CopyWords(const agl::UniformBlock& block, s32 member, const u8* pSrc, u32 count, bool whole) {
    u8* pDst = block.GetMemberData(member);
    const u32 stride = block.GetMemberStride(member);
    if (whole || stride == 1) {
        nn::util::CopyMemory(pDst, pSrc, static_cast<usize>(count) * sizeof(u32));
        return;
    }
    for (u32 i = 0; i < count; i++) {
        nn::util::CopyMemory(pDst, pSrc, sizeof(u32));
        pDst += stride * sizeof(u32);
        pSrc += sizeof(u32);
    }
}

/// The file of a loaded handle (null: none)
const u8* GetLoadedFile(ResourceLoadHandle& handle) {
    handle.WaitLoad();
    handle.Update();
    if (!handle.IsReady()) return nullptr;
    engine::res::Resource* pResource = handle.GetResource();
    engine::res::BinaryResource* pBinary =
        pResource != nullptr ? engine::res::CastBinaryResource(pResource) : nullptr;
    return pBinary != nullptr ? static_cast<const u8*>(pBinary->pData) : nullptr;
}

/// A task block's first contents (cull_task_block_init): the counts, and for the dynamic units every kind's id
void InitTaskBlock(const agl::ShaderStorageBlock& block, u32 n, s32 sWords, s32 bBytes, bool dynamic) {
    WriteWord(block.GetMemberData(TaskMember::Count), 0);
    WriteWord(block.GetMemberData(TaskMember::Version2), 0);
    WriteWord(block.GetMemberData(TaskMember::KindCapacity), kKindCapacity);
    WriteWord(block.GetMemberData(TaskMember::UnitCapacity), n);
    u8* pWordsAndBytes = block.GetMemberData(TaskMember::WordsAndBytes);
    WriteWord(pWordsAndBytes, static_cast<u32>(sWords));
    WriteWord(pWordsAndBytes + block.GetMemberStride(TaskMember::WordsAndBytes) * sizeof(u32), static_cast<u32>(bBytes));
    if (dynamic) {
        for (u32 i = 0; i < kKindCapacity; i++) {
            WriteWord(block.GetMemberData(TaskMember::KindIds) +
                          i * block.GetMemberStride(TaskMember::KindIds) * sizeof(u32),
                      i);
        }
    }
    block.FlushCurrentCopy();
}

}  // namespace

void FoliageUnitRecord::CreateTaskBlocks(sead::Heap* pHeap, s32 n, s32 sWords, s32 bBytes) {
    if (unk14 > 0) DestroyTaskBlocks();
    currentIndex = 0;
    unitCount = 0;
    sWords = nn::util::Max(sWords, 1);
    bBytes = nn::util::Max(bBytes, 1);
    // The dynamic units are double buffered, with room for 0x400 units of one word and byte each
    const bool dynamic = IsDynamic();
    const u32 setCount = dynamic ? 2u : 1u;
    if (dynamic) {
        sWords = 1;
        bBytes = 1;
        n = static_cast<s32>(kDynamicUnitCount);
    }
    blockSetCount = setCount;

    if (agl::ShaderStorageBlock* pBlocks = AllocStorageBlocks(pHeap, setCount)) {
        headerCount = setCount;
        pHeaders = pBlocks;
    }
    if (blockSetCount >= 1) {
        auto* pRings = static_cast<StorageBlockList*>(
            engine::heap_alloc(static_cast<u64>(blockSetCount) * sizeof(StorageBlockList), pHeap, kAllocAlignment));
        if (pRings != nullptr) {
            for (u32 i = 0; i < blockSetCount; i++) {
                StorageBlockList& ring = pRings[i];
                *reinterpret_cast<const void**>(&ring) = engine::pStorageBlockListVirtuals;
                ring.unk08 = 0;
                ring.bufferCount = 0;
                ring.currentIndex = 0;
                ring.blockCount = 0;
                ring.pBlocks = nullptr;
            }
            listCount = blockSetCount;
            pLists = pRings;
        }
    }

    for (u32 i = 0; i < blockSetCount; i++) {
        StorageBlockList& list = pLists[i < listCount ? i : 0u];
        MakeOneBlockList(list, pHeap);
        if (list.bufferCount != 0) {
            agl::ShaderStorageBlock& block = list.pBlocks[0];
            block.DeclareOfGame(TaskMember::MemberCount, pHeap);
            for (s32 k = 0; k < 4; k++) AddWordMember(block, 1);
            AddWordMember(block, 4);
            AddWordMember(block, kKindCapacity);
            block.AddMember(static_cast<u32>(n), kUnitBytes / sizeof(u32), kRawType, sizeof(u32));
            const auto round4 = [](u32 x) { return nn::util::AlignUp(x, 4); };
            AddWordMember(block, round4(static_cast<u32>(n)));
            AddWordMember(block, round4(static_cast<u32>(sWords)));
            AddWordMember(block, round4((static_cast<u32>(bBytes) + 3u) >> 2));
            block.AllocateMemoryOfGame(pHeap, 1, 1);
            AllocateOtherBlocks(list, pHeap);
        }

        // The header: the GPU address of the ring's current block
        agl::ShaderStorageBlock& header = pHeaders[i < headerCount ? i : 0u];
        header.DeclareOfGame(1, pHeap);
        header.AddMember(1, kAddressWords, kRawType, kAddressWords * sizeof(u32));
        header.AllocateMemoryOfGame(pHeap, 1, 1);

        StorageBlockList& ring = pLists[i < listCount ? i : 0u];
        InitTaskBlock(ring.GetCurrentBlock(), static_cast<u32>(n), sWords, bBytes, dynamic);
        if (ring.bufferCount > 1) {
            ring.currentIndex = 1 - ring.currentIndex;
            InitTaskBlock(ring.GetCurrentBlock(), static_cast<u32>(n), sWords, bBytes, IsDynamic());
        }

        const agl::ShaderStorageBlock& current = pHeaders[i < headerCount ? i : 0u];
        const u64 address = pLists[i < listCount ? i : 0u].GetCurrentBlock().GetBaseAddress();
        nn::util::CopyMemory(current.GetCpuAddress(), &address, sizeof(address));
        current.FlushCurrentCopy();
        if (IsDynamic()) currentIndex = 1 - currentIndex;
    }
}

void FoliageUnitRecord::Fill(ResourceLoadHandle& handle, sead::Heap* pHeap) {
    if (enabled == 0) return;
    const VegetationManager& manager = *s_pFoliageSystem->pManager;
    if (const u8* pFile = GetLoadedFile(handle)) {
        PlacementFileHeader header;
        nn::util::CopyMemory(&header, pFile, sizeof(header));
        const u32 n = header.unitCount;
        const bool version2 = header.version >= 2;
        const u32 sWords = version2 ? header.extraWords : 1u;
        const u32 bBytes = version2 ? header.extraBytes : 1u;
        const u8* pSrc = pFile + (version2 ? kHeaderBytesV2 : kHeaderBytesV1);
        CreateTaskBlocks(pHeap, static_cast<s32>(n), static_cast<s32>(sWords), static_cast<s32>(bBytes));
        unitCount = n;

        const StorageBlockList& list = GetCurrentList();
        const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
        WriteWord(block.GetMemberData(TaskMember::Version2), version2 ? 1u : 0u);
        WriteWord(block.GetMemberData(TaskMember::Count), n);
        if (header.kindCount != 0) {
            const u32 kinds = nn::util::Min(header.kindCount - 1u, kKindLimit - 1u) + 1u;
            for (u32 i = 0; i < kinds; i++) {
                const char* pName = reinterpret_cast<const char*>(pSrc + 1);
                const s32 id = kind == 0 ? manager.shootBranches.ids.FindShootBranchId(pName)
                                         : manager.shootLeaves.ids.FindShootLeafId(pName);
                pSrc += kKindNameBytes;
                WriteWord(block.GetMemberData(TaskMember::KindIds) +
                              i * block.GetMemberStride(TaskMember::KindIds) * sizeof(u32),
                          static_cast<u32>(nn::util::Max(id, 0)));
            }
        }
        nn::util::CopyMemory(block.GetMemberData(TaskMember::Units), pSrc, static_cast<usize>(n) * kUnitBytes);
        if (version2) {
            pSrc += static_cast<usize>(n) * kUnitBytes;
            CopyWords(block, TaskMember::UnitWords, pSrc, n, n == 1);
            pSrc += static_cast<usize>(n) * sizeof(u32);
            if (sWords != 0) {
                WriteMemberWordsOfGame(&block, block.GetCpuAddress(), TaskMember::ExtraWords, pSrc, 0, sWords);
                pSrc += static_cast<usize>(sWords) * sizeof(u32);
            }
            if (bBytes != 0) CopyWords(block, TaskMember::ExtraBytes, pSrc, ((bBytes - 1u) >> 2) + 1u, bBytes < 5);
        }
        list.GetCurrentBlock().FlushCurrentCopy();
        flags |= 1u;
    }
    handle.Unload();
    if (IsFilled()) return;

    // No file: a block of no units
    CreateTaskBlocks(pHeap, 1, 1, 1);
    const StorageBlockList& list = GetCurrentList();
    WriteWord(list.GetCurrentBlock().GetMemberData(TaskMember::Count), 0);
    list.GetCurrentBlock().FlushElement(0);
}

void FoliageGridRecord::Fill(ResourceLoadHandle& handle, u32 enabled, sead::Heap* pHeap) {
    if ((enabled & 1u) != 0) {
        handle.WaitLoad();
        handle.Update();
        if (handle.IsReady()) {
            if (unk0c > 0) {
                unitPlacement.Finalize();
                ReleaseBlocks(&cells);
                cellCount = 0;
            }
            engine::res::Resource* pResource = handle.GetResource();
            engine::res::BinaryResource* pBinary =
                pResource != nullptr ? engine::res::CastBinaryResource(pResource) : nullptr;
            if (pBinary != nullptr) {
                const u8* pFile = static_cast<const u8*>(pBinary->pData);
                u32 header[2];
                nn::util::CopyMemory(header, pFile, sizeof(header));
                const u32 version = header[0];
                const s32 count = static_cast<s32>(header[1]);
                cellCount = static_cast<u32>(count);
                // Version 3 on: the band values, then after the cells' two words each the extra count
                if (version > 2) {
                    nn::util::CopyMemory(fileValues, pFile + 2 * sizeof(u32), sizeof(fileValues));
                    s32 extraCount;
                    nn::util::CopyMemory(&extraCount, pFile + (static_cast<usize>(count) * 2 + 8) * sizeof(u32),
                                         sizeof(extraCount));
                    const s32 words = CreateBlocks(pHeap, count, extraCount);
                    u8 full = 1;
                    if (words != 0) {
                        // The whole file's first words, header and all
                        const agl::ShaderStorageBlock& block = cells.GetCurrentBlock();
                        const u32 stride = block.GetMemberStride(0);
                        if (words == 1 || stride == 1) {
                            nn::util::CopyMemory(block.GetMemberData(0), pFile, static_cast<usize>(static_cast<s64>(words)) << 2);
                        } else if (words > 0) {
                            CopyWords(block, 0, pFile, static_cast<u32>(words), false);
                        }
                        cells.GetCurrentBlock().FlushCurrentCopy();
                        full = 0;
                        loaded = 1;
                    }
                    tooLarge = full;
                }
            }
        }
    }
    handle.Unload();
    if ((loaded & 1u) == 0) {
        // No file: a block of no cells
        CreateBlocks(pHeap, 0, 0);
        WriteWord(cells.GetCurrentBlock().GetMemberData(0), 0);
        cells.GetCurrentBlock().FlushCurrentCopy();
    }
    drawList.InitArguments();
}

s32 FoliageGridRecord::CreateBlocks(sead::Heap* pHeap, s32 cellCount, s32 extraCount) {
    const s32 words = extraCount * 3 + cellCount * 2 + 9;
    if (pHeap->GetFreeSize() < static_cast<u32>(words * 4)) return 0;

    MakeOneBlockList(cells, pHeap);
    if (cells.bufferCount != 0) {
        agl::ShaderStorageBlock& block = *cells.pBlocks;
        DeclareOneMember(block, pHeap);
        AddWordMember(block, static_cast<u32>(words));
        block.AllocateMemoryOfGame(pHeap, 1, 1);
        AllocateOtherBlocks(cells, pHeap);
    }

    // The header: the GPU address of the cells' block
    DeclareOneMember(unitPlacement, pHeap);
    unitPlacement.AddMember(1, kAddressWords, kRawType, kAddressWords * sizeof(u32));
    unitPlacement.AllocateMemoryOfGame(pHeap, 1, 1);
    const u64 address = cells.GetCurrentBlock().GetBaseAddress();
    nn::util::CopyMemory(unitPlacement.GetCpuAddress(), &address, sizeof(address));
    unitPlacement.FlushCurrentCopy();
    return words;
}

void FoliageCounterList::InitArguments() {
    const u32 size = argument;
    const auto write = [size](const agl::ShaderStorageBlock& block) {
        const u32 arguments[ArgumentCount][4] = {{0, size, size, 0}, {0, size, size, 0}, {0, size, size, 0}};
        nn::util::CopyMemory(block.GetMemberData(0), arguments, sizeof(arguments));
        block.FlushCurrentCopy();
    };
    write(blocks.GetCurrentBlock());
    if (blocks.bufferCount > 1) {
        blocks.currentIndex = 1 - blocks.currentIndex;
        write(blocks.GetCurrentBlock());
    }
}

void FoliageMeshPlacement::Create(u32 kindValue, u32 index, sead::Heap* pHeap) {
    kind = kindValue;
    unk04 = index;
    recordCount = engine::pMeshPlacementRecordCounts[index];
    block.DeclareOfGame(6, pHeap);
    block.AddMember(1, 4, kRawType, sizeof(u32));
    block.AddMember(kPlacementCountMembers, 4, kRawType, sizeof(u32));
    for (u32 i = 0; i < 3; i++) AddWordMember(block, kPlacementListCapacity);
    block.AddMember(static_cast<u32>(recordCount), 0x10, kRawType, sizeof(u32));
    block.AllocateMemoryOfGame(pHeap, 2, 1);

    // Each copy's counts cleared: the dispatch's and the three arguments'
    const auto clear = [this] {
        const u8 zeros[0x30] = {};
        nn::util::CopyMemory(block.GetMemberData(0), zeros, 0x10);
        nn::util::CopyMemory(block.GetMemberData(1), zeros, 0x30);
        block.FlushCurrentCopy();
    };
    clear();
    block.SetCurrentCopy(1 - block.GetCurrentCopy());
    clear();
}

void InitGatherCounters(StorageBlockList* pBlocks) {
    const agl::ShaderStorageBlock& block = pBlocks->GetCurrentBlock();
    for (const u32 member : kGatherCounterMembers) WriteWord(block.GetMemberData(static_cast<s32>(member)), 0);
    pBlocks->GetCurrentBlock().FlushCurrentCopy();
}

namespace {

constexpr u32 kStateWords = 4;           // a lie or impostor state: a vec4
constexpr u8 kLieStateType = 8;
constexpr u32 kLieStateAlignment = 0x10;
constexpr u32 kTransStateAlignment = 4;
constexpr u32 kLieStatesPerUnk580 = 64;
constexpr u32 kLowTreeStateShift = 5;    // a LowTree unit has 32 leaf states

// An impostor's first state: {0, -1, -1, 1.0}
struct TransState {
    u32 unk0 = 0;
    u32 unk1 = 0xffffffffu;
    u32 unk2 = 0xffffffffu;
    f32 unk3 = 1.0f;
};
struct LieState {
    u64 unk0 = 0;
    u64 unk8 = 0;
};

// The states of the list's current block: the lie states at the member's stride, the impostor states packed
void FillStates(const StorageBlockList& list, u32 count, bool isTrans) {
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    for (u32 i = 0; i < count; i++) {
        if (isTrans) {
            const TransState state;
            nn::util::CopyMemory(block.GetMemberData(0) + i * sizeof(TransState), &state, sizeof(state));
        } else {
            const LieState state;
            nn::util::CopyMemory(block.GetMemberData(0) + i * block.GetMemberStride(0) * sizeof(u32), &state,
                                 sizeof(state));
        }
    }
}

// A state list of count states, filled with their first state. The engine takes the load's argument by value here:
// its copy holds a reference to the stage resource
void CreateStateList(const FoliageScene& scene, StorageBlockList& list, u32 count, bool isTrans,
                     const FoliageSceneLoadArg& arg) {
    if (scene.unk00c > 0) FoliageGridRecord::ReleaseBlocks(&list);
    if (arg.pStage != nullptr) nn::os::AtomicRef<u32>(arg.pStage->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);

    sead::Heap* pHeap = arg.pHeap;
    MakeOneBlockList(list, pHeap);
    if (list.bufferCount != 0) {
        agl::ShaderStorageBlock& block = list.pBlocks[0];
        block.DeclareOfGame(1, pHeap);
        if (isTrans) {
            block.AddMember(count, kStateWords, kRawType, kTransStateAlignment);
        } else {
            block.AddMember(count, kStateWords, kLieStateType, kLieStateAlignment);
        }
        block.AllocateMemoryOfGame(pHeap, 1, 1);
        AllocateOtherBlocks(list, pHeap);
    }
    if (arg.pStage != nullptr) ReleaseStageResource(arg.pStage->AsParamResource(), s_pReleaseQueue);

    FillStates(list, count, isTrans);
    list.GetCurrentBlock().FlushCurrentCopy();
    if (list.bufferCount > 1) {
        list.SwapBuffer();
        FillStates(list, count, isTrans);
        list.GetCurrentBlock().FlushElement(0);
    }
}

// The states of a unit record: one a unit (a LowTree unit's leaves: 32), one when the record is not filled
u32 GetStateCount(const FoliageUnitRecord& record, bool isLowTreeLeaves) {
    const u32 count = record.IsFilled() ? record.unitCount : 1u;
    return isLowTreeLeaves ? count << kLowTreeStateShift : count;
}

}  // namespace

void FoliageSystem::SetUpScene(FoliageSceneLoadArg& arg) {
    using Flag30 = FoliageSystemFlag30;
    using Flag31 = FoliageSystemFlag31;
    if (NN_UTIL_HAS_ANY(flags30, Flag30::NoShaderTable)) return;

    for (auto* pName : {&arg.folder, &arg.banc, &arg.area}) pName->terminate();
    FoliageSceneLoadArg own;
    own.pHeap = pHeap;
    own.pStage = arg.pStage;
    if (own.pStage != nullptr) nn::os::AtomicRef<u32>(own.pStage->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
    own.folder = arg.folder;
    own.banc = arg.banc;
    own.area = arg.area;
    areaName = arg.area;

    Flag30 plants30 = Flag30::None;
    Flag31 plants31 = Flag31::None;
    if (own.pStage != nullptr && own.pStage->pParam != nullptr) {
        const ResFoliageScene& param = *own.pStage->pParam;
        if (param.IsEnableUndergrowth4()) plants30 = plants30 | Flag30::Undergrowth4Draw;
        if (param.IsEnableUndergrowth8()) plants30 = plants30 | Flag30::Undergrowth8Draw;
        if (param.IsEnableMoss()) plants30 = plants30 | Flag30::MossDraw;
        if (param.IsEnableFrost()) plants31 = plants31 | Flag31::FrostDraw;
        if (param.IsEnableTurf()) plants31 = plants31 | Flag31::GatherDraw;
        if (param.IsEnableStone()) plants31 = plants31 | Flag31::StoneDraw;
        if (param.IsEnableForest()) plants31 = plants31 | Flag31::ForestDraw;
    }
    flags30 = (flags30 & ~(Flag30::Undergrowth4Draw | Flag30::Undergrowth8Draw | Flag30::MossDraw)) | plants30;
    flags31 = (flags31 & ~(Flag31::FrostDraw | Flag31::GatherDraw | Flag31::StoneDraw | Flag31::ForestDraw)) | plants31;

    if (pCullContext != nullptr) SetUpContextScene(pCullContext, own);
    if (own.pStage != nullptr) ReleaseStageResource(own.pStage->AsParamResource(), s_pReleaseQueue);
}

void FoliageScene::Load(FoliageSceneLoadArg& arg) {
    constexpr u32 kGridCount = sizeof(grids) / sizeof(grids[0]);
    constexpr u32 LowTree = 0;
    constexpr u32 Ornament = 1;

    u8 gridEnabled[kGridCount] = {};   // (bit 0)
    if (arg.pStage != nullptr && arg.pStage->pParam != nullptr) {
        const ResFoliageScene& param = *arg.pStage->pParam;
        gridEnabled[0] = param.IsEnableUndergrowth4();
        gridEnabled[1] = param.IsEnableUndergrowth8();
        gridEnabled[2] = param.IsEnableMoss();
        gridEnabled[3] = param.IsEnableTurf();
        gridEnabled[4] = param.IsEnableStone();
        gridEnabled[5] = param.IsEnableForest();
    }

    FoliageUnitRecord& lowTree = units[1][LowTree];
    FoliageUnitRecord& ornament = units[1][Ornament];
    ResourceLoadHandle unitHandles[2];
    for (u32 kind = 0; kind < 2; kind++) {
        const char* pFolder = arg.folder.cstr();
        const char* pBanc = arg.banc.cstr();
        units[1][kind].LoadFile(&unitHandles[kind], pFolder, pBanc);
    }
    ResourceLoadHandle gridHandles[kGridCount];
    for (u32 i = 0; i < kGridCount; i++) {
        const char* pFolder = arg.folder.cstr();
        const char* pBanc = arg.banc.cstr();
        const char* pArea = arg.area.cstr();
        grids[i].LoadFile(&gridHandles[i], pFolder, pBanc, pArea, (gridEnabled[i] & 1u) != 0);
    }
    for (u32 kind = 0; kind < 2; kind++) {
        units[1][kind].Fill(unitHandles[kind], arg.pHeap);
    }
    for (u32 i = 0; i < kGridCount; i++) {
        grids[i].Fill(gridHandles[i], gridEnabled[i] & 1u, arg.pHeap);
    }

    // The leaf meshes' lie states: Ornament's (and 64 for each of unk580), LowTree's
    CreateStateList(*this, lieStateOrnament, GetStateCount(ornament, false) + unk580 * kLieStatesPerUnk580, false, arg);
    CreateStateList(*this, lieStateLowTree, GetStateCount(lowTree, true), false, arg);

    // The impostors' states: Ornament's leaves, LowTree's leaves and branches, each for the main pass and the depth
    // shadow
    StorageBlockList* const transStates[2][3] = {
        {&transStateShootLeafOrnament, &transStateShootLeafLowTree, &transStateShootBranchLowTree},
        {&transStateShootLeafOrnamentShadow, &transStateShootLeafLowTreeShadow, &transStateShootBranchLowTreeShadow},
    };
    for (u32 kind = 0; kind < 3; kind++) {
        const FoliageUnitRecord& record = kind == 0 ? ornament : lowTree;
        for (u32 pass = 0; pass < 2; pass++) {
            CreateStateList(*this, *transStates[pass][kind], GetStateCount(record, kind == 1), true, arg);
        }
    }

    nn::os::AtomicRef<u32>(state).fetch_or(FoliageSceneState::Ready, nn::os::MemoryOrder_Acquire);
    for (u32 i = kGridCount; i-- > 0;) gridHandles[i].Finalize();
    unitHandles[Ornament].Finalize();
    unitHandles[LowTree].Finalize();
}

}  // namespace gsys

