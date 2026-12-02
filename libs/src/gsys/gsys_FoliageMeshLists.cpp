#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Memory.h"

namespace gsys {
namespace {

constexpr u32 kArgumentSize = 0x10;

// An indirect dispatch's arguments as a list's first use finds them
struct DispatchArguments {
    u32 x = 0;
    u32 y = 1;
    u32 z = 1;
    u32 count = 0;
};
static_assert(sizeof(DispatchArguments) == kArgumentSize);

struct CountPair {
    u32 count = 0;
    u32 unk04 = 0;
};

u32 ReadWord(const agl::ShaderStorageBlock& block, s32 member, u32 index = 0) {
    u32 value;
    nn::util::CopyMemory(&value, block.GetMemberAddress(member) + index * sizeof(u32), sizeof(value));
    return value;
}

void WriteWord(const agl::ShaderStorageBlock& block, s32 member, u32 value) {
    nn::util::CopyMemory(block.GetMemberAddress(member), &value, sizeof(value));
}

void ClearPair(const agl::ShaderStorageBlock& block, s32 member) {
    const CountPair pair;
    nn::util::CopyMemory(block.GetMemberAddress(member), &pair, sizeof(pair));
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
    block.BeginCpuRead(kReadSize);
    *pDrawn = ReadWord(block, 0);
}

void ResetPlacementList(StorageBlockList& list, u32* pCount, u32* pDrawn) {
    list.SwapBuffer();
    ReadCounts(list, 1, pCount, pDrawn);
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    ClearPair(block, 0);
    WriteWord(block, 1, 0);
    block.FlushCurrentCopy();
}

void ResetBladeList(StorageBlockList& list, u32* pCount, u32* pDrawn, u32 max) {
    list.SwapBuffer();
    ReadCounts(list, 1, pCount, pDrawn);
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    for (s32 member = 0; member < 6; member += 2) {
        ClearPair(block, member);
        WriteWord(block, member + 1, 0);
    }
    WriteWord(block, 6, max);
    block.FlushCurrentCopy();
}

void ResetLeafList(StorageBlockList& list, u32* pCount, u32* pDrawn, u32 max) {
    list.SwapBuffer();
    ReadCounts(list, 11, pCount, pDrawn);
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    ClearPair(block, 0);
    WriteWord(block, 1, 0);
    ClearPair(block, 8);
    WriteWord(block, 9, 0);
    for (s32 member = 2; member < 8; member += 2) {
        ClearPair(block, member);
        WriteWord(block, member + 1, 0);
    }
    WriteWord(block, 10, max);
    WriteWord(block, 11, 0);
    block.FlushCurrentCopy();
}

// (the list's old block is read, its new one written)
void ResetLeafTemp(StorageBlockList& list) {
    list.GetCurrentBlock().BeginCpuRead(kArgumentSize);
    list.SwapBuffer();
    WriteDispatchArguments(list.GetCurrentBlock());
    list.GetCurrentBlock().FlushCurrentCopy();
}

}  // namespace

void FoliageMeshPlacement::ReadBack() {
    block.FlipCopy();
    block.InvalidateCurrentCopy();
    block.BeginCpuRead(kArgumentSize);
    unk98 = ReadWord(block, 0, 3);
    unk9c = ReadWord(block, 0, 0);
    if (kind == Kind_ThreeArguments) {
        for (u32 i = 0; i < ArgumentCount; i++) {
            block.BeginCpuRead(kArgumentSize);
            argumentCounts[i] = ReadWord(block, 1, i * kArgumentSize / sizeof(u32) + 3);
        }
    }

    const u8 zeros[kArgumentSize] = {};
    nn::util::CopyMemory(block.GetMemberAddress(0), zeros, sizeof(zeros));
    for (u32 i = 0; i < ArgumentCount; i++) {
        nn::util::CopyMemory(block.GetMemberAddress(1) + i * kArgumentSize, zeros, sizeof(zeros));
    }
    block.FlushCurrentCopy();
}

void FoliageMeshObjects::ResetLists() {
    flower.SwapBuffer();
    const agl::ShaderStorageBlock& flowers = flower.GetCurrentBlock();
    flowerCount = ReadWord(flowers, 1);
    ClearPair(flowers, 0);
    WriteWord(flowers, 1, 0);
    flowers.FlushCurrentCopy();

    ResetPlacementList(meshPlacement1, &gatherTriangleCount, &unk1b4);
    ResetPlacementList(meshPlacement4, &placement4Count, &unk1ec);
    ResetLeafList(leaf, &leafCount, &unk064, leafMax);
    ResetLeafTemp(meshTempUndergrowth4);
    ResetLeafTemp(meshTempUndergrowth8);
    ResetLeafTemp(meshTempLowTree);
    ResetBladeList(blade, &bladeCount, &unk13c, bladeMax);
    ResetBladeList(stalk, &stalkCount, &unk174, stalkMax);
    for (FoliageMeshPlacementSet& set : placements) {
        set.shootLeafOrnament.ReadBack();
        set.shootLeafLowTree.ReadBack();
        set.shootBranchLowTree.ReadBack();
    }

    turfTemp.SwapBuffer();
    const agl::ShaderStorageBlock& turf = turfTemp.GetCurrentBlock();
    turf.BeginCpuRead(kArgumentSize);
    WriteDispatchArguments(turf);
    turf.FlushCurrentCopy();
}

}  // namespace gsys
