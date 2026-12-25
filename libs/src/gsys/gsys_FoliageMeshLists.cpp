#include "engine/engine_Deviation.h"
#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Memory.h"

namespace gsys {
namespace {

constexpr u32 kArgumentSize = 0x10;

// An indirect dispatch's arguments as a list's first use finds them (the game's own for the temporary lists)
struct DispatchArguments {
    u32 x = 0;
    u32 y = 1;
    u32 z = 1;
    u32 count = 0;
};
static_assert(sizeof(DispatchArguments) == kArgumentSize);

// An indirect mesh draw's, as Vulkan reads them (NVN: the count and the first)
struct DrawArguments {
    u32 x = 0;
    u32 y = 1;
    u32 z = 1;
};

u32 ReadWord(const agl::ShaderStorageBlock& block, s32 member, u32 index = 0) {
    u32 value;
    nn::util::CopyMemory(&value, block.GetMemberAddress(member) + index * sizeof(u32), sizeof(value));
    return value;
}

void WriteWord(const agl::ShaderStorageBlock& block, s32 member, u32 value) {
    nn::util::CopyMemory(block.GetMemberAddress(member), &value, sizeof(value));
}

// DEVIATION(cull-list-vulkan-records): the game zeroes NVN's record, {count, first}; Vulkan reads {x, y, z}, whose y and
// z are 1
void ClearDraw(const agl::ShaderStorageBlock& block, s32 member) {
    OUNCE_DEVIATION(cull-list-vulkan-records);
    const DrawArguments arguments;
    nn::util::CopyMemory(block.GetMemberAddress(member), &arguments, sizeof(arguments));
}

void WriteDispatchArguments(const agl::ShaderStorageBlock& block) {
    const DispatchArguments arguments;
    nn::util::CopyMemory(block.GetMemberAddress(0), &arguments, sizeof(arguments));
}

// The number of elements the GPU listed, and of those it drew
void ReadCounts(const StorageBlockList& list, s32 countMember, u32* pCount, u32* pDrawn) {
    constexpr u32 kReadSize = 0xc;
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    *pCount = ReadWord(block, countMember);
    block.AskCpuRead(kReadSize);
    *pDrawn = ReadWord(block, 0);
}

void ResetBladeList(StorageBlockList& list, u32* pCount, u32* pDrawn, u32 max) {
    list.SwapBuffer();
    ReadCounts(list, 1, pCount, pDrawn);
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    for (s32 member = 0; member < 6; member += 2) {
        ClearDraw(block, member);
        WriteWord(block, member + 1, 0);
    }
    WriteWord(block, 6, max);
    block.FlushCurrentCopy();
}

void ResetLeafList(StorageBlockList& list, u32* pCount, u32* pDrawn, u32 max) {
    list.SwapBuffer();
    ReadCounts(list, 11, pCount, pDrawn);
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    ClearDraw(block, 0);
    WriteWord(block, 1, 0);
    ClearDraw(block, 8);
    WriteWord(block, 9, 0);
    for (s32 member = 2; member < 8; member += 2) {
        ClearDraw(block, member);
        WriteWord(block, member + 1, 0);
    }
    WriteWord(block, 10, max);
    WriteWord(block, 11, 0);
    block.FlushCurrentCopy();
}

// (the list's old block is read, its new one written)
void ResetLeafTemp(StorageBlockList& list) {
    list.GetCurrentBlock().AskCpuRead(kArgumentSize);
    list.SwapBuffer();
    WriteDispatchArguments(list.GetCurrentBlock());
    list.GetCurrentBlock().FlushCurrentCopy();
}

}  // namespace

void FoliageMeshPlacement::ReadBack() {
    block.FlipCopy();
    block.InvalidateCurrentCopy();
    block.AskCpuRead(kArgumentSize);
    unk98 = ReadWord(block, 0, 3);
    unk9c = ReadWord(block, 0, 0);
    if (kind == Kind_ThreeArguments) {
        for (u32 i = 0; i < ArgumentCount; i++) {
            block.AskCpuRead(kArgumentSize);
            argumentCounts[i] = ReadWord(block, 1, i * kArgumentSize / sizeof(u32) + 3);
        }
    }

    // DEVIATION(cull-list-vulkan-records): the game zeroes the four records; Vulkan's dispatch reads y and z, which are 1
    OUNCE_DEVIATION(cull-list-vulkan-records);
    const DispatchArguments arguments;
    nn::util::CopyMemory(block.GetMemberAddress(0), &arguments, sizeof(arguments));
    for (u32 i = 0; i < ArgumentCount; i++) {
        nn::util::CopyMemory(block.GetMemberAddress(1) + i * kArgumentSize, &arguments, sizeof(arguments));
    }
    block.FlushCurrentCopy();
}

void FoliageCountedList::Reset() {
    list.SwapBuffer();
    ReadCounts(list, 1, &count, &drawn);
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    ClearDraw(block, 0);
    WriteWord(block, 1, 0);
    block.FlushCurrentCopy();
}

void FoliageMeshObjects::ResetLists() {
    // (the flowers' list: no read of what was drawn)
    flower.list.SwapBuffer();
    const agl::ShaderStorageBlock& flowers = flower.list.GetCurrentBlock();
    flower.count = ReadWord(flowers, 1);
    ClearDraw(flowers, 0);
    WriteWord(flowers, 1, 0);
    flowers.FlushCurrentCopy();

    meshPlacement1.Reset();
    meshPlacement4.Reset();
    ResetLeafList(leaf, &leafCount, &leafDrawn, leafMax);
    ResetLeafTemp(meshTempUndergrowth4);
    ResetLeafTemp(meshTempUndergrowth8);
    ResetLeafTemp(meshTempLowTree);
    ResetBladeList(blade, &bladeCount, &bladeDrawn, bladeMax);
    ResetBladeList(stalk, &stalkCount, &stalkDrawn, stalkMax);
    for (FoliageMeshPlacementSet& set : placements) {
        set.shootLeafOrnament.ReadBack();
        set.shootLeafLowTree.ReadBack();
        set.shootBranchLowTree.ReadBack();
    }

    turfTemp.SwapBuffer();
    const agl::ShaderStorageBlock& turf = turfTemp.GetCurrentBlock();
    turf.AskCpuRead(kArgumentSize);
    WriteDispatchArguments(turf);
    turf.FlushCurrentCopy();
}

}  // namespace gsys
