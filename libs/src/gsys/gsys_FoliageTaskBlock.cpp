// The foliage unit records' GPU blocks: made for a number of units, filled from the placement file
#include <limits>
#include <new>

#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace {

constexpr u32 DynamicUnitCount = 0x400;
constexpr u32 StorageAlignment = 0x40;
constexpr u8 Uint64Type = 0x14;

agl::ShaderStorageBlock* CreateBlocks(sead::Heap* pHeap, u32 count) {
    auto* pBlocks = static_cast<agl::ShaderStorageBlock*>(
        AllocateFromHeap(pHeap, count * sizeof(agl::ShaderStorageBlock), alignof(agl::ShaderStorageBlock)));
    if (pBlocks == nullptr) return nullptr;
    for (u32 i = 0; i < count; i++) {
        auto* pBlock = new (&pBlocks[i]) agl::ShaderStorageBlock;
        pBlock->SetElementCount(1);
        pBlock->SetCopies(1);
        pBlock->SetLayoutFlags(agl::UniformBlock::LayoutFlag_Std430);
        pBlock->SetAlignment(StorageAlignment);
    }
    return pBlocks;
}

bool IsStd430(const agl::UniformBlock& block) {
    return (block.GetLayoutFlags() & agl::UniformBlock::LayoutFlag_Std430) != 0;
}

}  // namespace

void FoliageUnitRecord::CreateTaskBlocks(sead::Heap* pHeap, u32 n, s32 sWords, s32 bBytes) {
    if (unk14 > 0) DestroyTaskBlocks();
    currentIndex = 0;
    unitCount = 0;
    sWords = nn::util::Max(sWords, 1);
    bBytes = nn::util::Max(bBytes, 1);
    if (IsDynamic()) {
        n = DynamicUnitCount;
        sWords = 1;
        bBytes = 1;
    }
    blockSetCount = IsDynamic() ? 2 : 1;

    pHeaders = CreateBlocks(pHeap, blockSetCount);
    headerCount = blockSetCount;
    pLists = static_cast<StorageBlockList*>(
        AllocateFromHeap(pHeap, blockSetCount * sizeof(StorageBlockList), alignof(StorageBlockList)));
    for (u32 i = 0; i < blockSetCount; i++) new (&pLists[i]) StorageBlockList;
    listCount = blockSetCount;

    for (u32 i = 0; i < blockSetCount; i++) {
        StorageBlockList& list = pLists[i];
        list.unk08 = (list.unk08 & ~3u) | 1u;
        list.bufferCount = 1;
        list.currentIndex = 0;
        list.pBlocks = CreateBlocks(pHeap, 1);
        list.blockCount = 1;
        agl::ShaderStorageBlock& block = list.pBlocks[0];
        const bool std430 = IsStd430(block);
        block.Declare(FoliageTaskBlockMemberCount, pHeap);
        ForEachFoliageTaskBlockMember(n, sWords, bBytes, std430, [&](u32 count, u32 words, u8 type, u32 alignment) {
            block.AddMember(count, words, type, alignment);
        });
        block.AllocateMemory(pHeap, 1, 1);

        // The header: the block's GPU address
        agl::ShaderStorageBlock& header = pHeaders[i];
        header.Declare(1, pHeap);
        header.AddMember(1, 2, Uint64Type, 8);
        header.AllocateMemory(pHeap, 1, 1);

        InitFoliageTaskBlock(CalcFoliageTaskBlockLayout(n, sWords, bBytes, std430), std430, n, sWords, bBytes,
                             IsDynamic(), block.GetCpuAddress());
        FlushCurrentCopy(block);
        const u64 address = block.GetBaseAddress();
        nn::util::CopyMemory(header.GetCpuAddress(), &address, sizeof(address));
        FlushCurrentCopy(header);
        if (IsDynamic()) currentIndex = 1 - currentIndex;
    }
}

void FoliageUnitRecord::Fill(ResourceLoadHandle& handle, sead::Heap* pHeap, const VegetationManager& manager) {
    if (enabled == 0) return;
    if (const u8* pFile = WaitResourceFile(handle)) {
        FoliagePlacementHeader header;
        ParseFoliagePlacementHeader(pFile, std::numeric_limits<usize>::max(), header);
        const s32 sWords = static_cast<s32>(header.sWords);
        const s32 bBytes = static_cast<s32>(header.bBytes);
        CreateTaskBlocks(pHeap, header.instanceCount, sWords, bBytes);
        unitCount = header.instanceCount;

        const agl::ShaderStorageBlock& block = GetCurrentList().GetCurrentBlock();
        const bool std430 = IsStd430(block);
        const FoliageParamIdMap& ids = kind == 0 ? manager.shootBranches.ids : manager.shootLeaves.ids;
        FillFoliageTaskBlock(pFile, header,
                             CalcFoliageTaskBlockLayout(header.instanceCount, nn::util::Max(sWords, 1), nn::util::Max(bBytes, 1),
                                                        std430),
                             std430, ids, block.GetCpuAddress());
        FlushCurrentCopy(block);
        flags |= 1u;
    }
    handle.Unload();
    if (IsFilled()) return;

    // No file: a block of no units
    CreateTaskBlocks(pHeap, 1, 1, 1);
    const agl::ShaderStorageBlock& block = GetCurrentList().GetCurrentBlock();
    const u32 count = 0;
    nn::util::CopyMemory(GetMemberData(block, 0), &count, sizeof(count));
    FlushCurrentCopy(block);
}

}  // namespace gsys
