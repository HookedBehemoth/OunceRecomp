// The occluder's creation: the grid's memory and its pyramid's.
#include <bit>

#include "gsys/gsys_Occluder.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

namespace {

constexpr s32 kAlignment = 8;

/// An array of the engine's buffer class: left as it is when the count is not positive or the heap is full
template <typename T>
void AllocBuffer(u32* pCount, T** ppData, s32 count, sead::Heap* pHeap) {
    if (count <= 0) return;
    T* pData = new (pHeap, kAlignment, std::nothrow) T[static_cast<usize>(count)];
    if (pData == nullptr) return;
    *pCount = static_cast<u32>(count);
    *ppData = pData;
}

/// The pyramid's first level is half of the next power of two
s32 GetFirstLevelSize(u32 size) {
    if (size == 0) return 0;
    return static_cast<s32>(std::bit_ceil(size) / 2);
}

}  // namespace

void GridProjSetup::Create(s32 width, s32 height, sead::Heap* pHeap) {
    AllocBuffer(&columnCount, &pColumns, width, pHeap);
    AllocBuffer(&rowCount, &pRows, height, pHeap);
    SetSize(width, height);
}

void GridOccluder::Create(s32 width, s32 height, sead::Heap* pHeap, sead::Heap* pDebugHeap) {
    producerProj.Create(width, height, pHeap);

    const s32 cells = width * height;
    pGridAbs = new (pHeap, kAlignment, std::nothrow) f32[static_cast<usize>(cells)];
    pGridNegative = new (pHeap, kAlignment, std::nothrow) u8[static_cast<usize>(cells)]();
    AllocBuffer(&cellCount, &pCells, cells, pHeap);

    currentProj.Create(width, height, pHeap);
    if (pDebugHeap != nullptr) AllocBuffer(&rectCount, &pRects, cells, pDebugHeap);
    currentProj.SetSize(width, height);

    flags |= GridOccluderFlag::kRebuildLevels;
    s32 levelWidth = GetFirstLevelSize(static_cast<u32>(width));
    s32 levelHeight = GetFirstLevelSize(static_cast<u32>(height));
    if (levelWidth <= 1 && levelHeight <= 1) return;
    s32 levels = 0;
    s32 pyramidCells = 0;
    do {
        pyramidCells += levelWidth * levelHeight;
        levels += 1;
        levelWidth /= 2;
        levelHeight /= 2;
    } while (levelWidth > 1 || levelHeight > 1);
    AllocBuffer(&levelCapacity, &pLevels, levels, pHeap);
    AllocBuffer(&pyramidCount, &pPyramid, pyramidCells, pHeap);
}

}  // namespace gsys
