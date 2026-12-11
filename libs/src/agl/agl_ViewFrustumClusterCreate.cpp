// The creation of a view's light clusters: their sizes and blocks.
#include "agl/agl_ViewFrustumCluster.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_Heap.h"

namespace agl {

namespace {

constexpr s32 kAlignment = 8;
constexpr u32 kCopies = 2;

// the members' types
constexpr u8 kTypeUint = 0x01;
constexpr u8 kTypeVec4 = 0x08;
constexpr u8 kTypeUvec4 = 0x0a;
constexpr u8 kTypeStruct = 0x14;

constexpr u32 kHeaderWords = sizeof(ViewFrustumClusterHeader) / sizeof(u32);
constexpr u32 kIndicesPerType = 0x80;
constexpr s32 kIndicesPerCluster = 2;

}  // namespace

void ViewFrustumCluster::CreateBlocks(sead::Heap* pHeap) {
    headerBlock.DeclareOfGame(3, pHeap);
    headerBlock.AddMember(1, kHeaderWords, kTypeStruct, 16);
    headerBlock.AddMember(3, 4, kTypeVec4, 16);    // the view matrix
    headerBlock.AddMember(4, 4, kTypeUvec4, 16);   // the counters
    headerBlock.AllocateMemoryOfGame(pHeap, kCopies, 1);

    indexBlock.DeclareOfGame(1, pHeap);
    indexBlock.AddMember(types * kIndicesPerType, 4, kTypeStruct, 16);
    indexBlock.AllocateMemoryOfGame(pHeap, kCopies, 1);

    tempBlock.DeclareOfGame(1, pHeap);
    tempBlock.AddMember(1, 1, kTypeUint, 4);
    tempBlock.AllocateMemoryOfGame(pHeap, 1, 1);
    *reinterpret_cast<u32*>(tempBlock.GetMemberAddress(0)) = 0;
    tempBlock.FlushCurrentCopy();
}

void ViewFrustumCluster::Create(const ViewFrustumClusterSetup& setup, sead::Heap* pHeap) {
    const sead::Heap& heap = pHeap != nullptr ? *pHeap : *sead::GetCurrentHeap();
    const s64 freeBefore = static_cast<s64>(heap.GetFreeSize());

    maxX = setup.sizeX;
    maxY = setup.sizeY;
    maxZ = setup.sizeZ;
    sizeX = static_cast<u32>(setup.sizeX);
    sizeY = static_cast<u32>(setup.sizeY);
    sizeZ = static_cast<u32>(setup.sizeZ);
    objectMask = setup.objectMask;
    types = static_cast<u8>(setup.types);
    elementCount = setup.elementCount;
    indexVectorCount = (elementCount + types * maxX * maxY * maxZ * kIndicesPerCluster + 3) / 4;

    if (types != 0) {
        if (u32* pData = new (pHeap, kAlignment, std::nothrow) u32[types]()) {
            pCounters = pData;
            counterCount = types;
        }
    }
    for (u32 i = 0; i < counterCount; ++i) pCounters[i] = 0;

    CreateBlocks(pHeap);
    UpdateHeader(false);
    heapSize = freeBefore - static_cast<s64>(heap.GetFreeSize());
    flags = (flags & ~ViewFrustumClusterFlag::kGateEnabled) | setup.gate;
}

}  // namespace agl
