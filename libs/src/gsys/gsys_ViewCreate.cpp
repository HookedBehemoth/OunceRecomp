// A view's creation, when a scene loads.
#include "gsys/gsys_ViewCreate.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

namespace {

constexpr s32 kAlignment = 8;
constexpr u32 kCameraCount = 0x1c;
constexpr u32 kTextureTableCount = 0x20;
constexpr u32 kCopies = 2;
constexpr u32 kClusterCameraCount = 3;

void CreateDrawList(ViewDrawList& list, s32 capacity, sead::Heap* pHeap) {
    if (auto* pEntries = new (pHeap, kAlignment, std::nothrow) ViewDrawEntry[static_cast<usize>(capacity)]) {
        list.capacity = static_cast<u32>(capacity);
        list.pEntries = pEntries;
    }
}

RmViewShadowHolder* CreateShadowHolder(sead::Heap* pHeap) {
    auto* pHolder = new (pHeap, kAlignment) RmViewShadowHolder;
    for (s32& group : pHolder->vfxGroups) group = -1;
    return pHolder;
}

}  // namespace

void RmViewRecord::Create(u32 slot, const ViewSetup& setup, const ViewHeaps& heaps) {
    pShadowHolder = CreateShadowHolder(heaps.pHeap);
    BindVfxDefaultTextures();
    viewSlot = static_cast<u8>(slot);
    CreateViewBlocks(*this, {setup.envBlockCount, kCameraCount, kTextureTableCount, kCopies, setup.envUserDataSize}, heaps.pHeap);

    const s32 capacity = setup.drawListCapacity;
    if (capacity > 0) {
        for (ViewDrawList& list : drawLists) CreateDrawList(list, capacity, heaps.pHeap);
        if (auto** ppEntries = new (heaps.pHeap, kAlignment, std::nothrow) ViewDrawEntry*[static_cast<usize>(capacity)]) {
            ppSorted = ppEntries;
            sortedCount = 0;
            sortedCapacity = capacity;
        }
        flags54dc |= Flag54dc_DrawLists;
    }

    BeginFrame(false, 0);
    unk0b = 0;
    for (u32 i = 5; i <= 22; ++i) GetCamera(i).viewFlags = GetCamera(i).viewFlags | agl::ViewCameraViewFlag::Unk0;
    for (u32 i = 0; i <= 9; ++i) GetCamera(i).viewFlags = GetCamera(i).viewFlags | agl::ViewCameraViewFlag::Unk4;

    occluder.Create(setup.occluderWidth, setup.occluderHeight, heaps.pHeap, heaps.pDebugHeap);
    occluder.producerProj.SetSize(setup.occluderWidth, setup.occluderHeight);
    occluder.currentProj.SetSize(setup.occluderWidth, setup.occluderHeight);
    occluder.flags |= GridOccluderFlag::kRebuildLevels;

    smallBlock.Create(setup.cluster, heaps.pHeap);
    for (u32 i = 0; i < kClusterCameraCount; ++i) GetCamera(i).pCluster = &smallBlock;
}

}  // namespace gsys
