// A view's frame start.
#include "gsys/gsys_ViewCreate.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

namespace {

constexpr u32 kClusterFlag_NoDraw = 1u << 3;
constexpr s32 kCurrentCopy = -1;
constexpr s8 kNoQueueSet = -1;

/// Puts the entry into the heap of `count` entries (numbered from 1) from place `index` down
void SiftDown(ViewDrawEntry** ppHeap, s32 index, s32 count, ViewDrawEntry* pEntry) {
    for (s32 child = index * 2; child <= count; child = index * 2) {
        if (child < count && ppHeap[child - 1]->sortKey < ppHeap[child]->sortKey) child += 1;
        if (ppHeap[child - 1]->sortKey <= pEntry->sortKey) break;
        ppHeap[index - 1] = ppHeap[child - 1];
        index = child;
    }
    ppHeap[index - 1] = pEntry;
}

/// Heap sort by the key, ascending
void SortEntries(ViewDrawEntry** ppEntries, s32 count) {
    for (s32 i = count / 2; i > 0; --i) SiftDown(ppEntries, i, count, ppEntries[i - 1]);
    for (s32 last = count - 1; last > 0; --last) {
        ViewDrawEntry* pEntry = ppEntries[last];
        ppEntries[last] = ppEntries[0];
        SiftDown(ppEntries, 1, last, pEntry);
    }
}

}  // namespace

void RmViewRecord::SortDrawEntries() {
    nn::os::LockMutex(&sortedMutex);
    sortedCount = 0;
    const ViewDrawList& list = drawLists[drawListIndex];
    for (s32 i = 0; i < list.count; ++i) {
        if (sortedCount >= sortedCapacity) break;
        ppSorted[sortedCount] = &list.pEntries[i];
        sortedCount += 1;
    }
    SortEntries(ppSorted, sortedCount);
    nn::os::UnlockMutex(&sortedMutex);
}

void RmViewRecord::BeginFrame(bool draw, s32 copy) {
    const bool hasDrawLists = (flags54dc & Flag54dc_DrawLists) == Flag54dc_DrawLists;
    flags54dc = static_cast<u16>((flags54dc & ~Flag54dc_FrameMask) | Flag54dc_Started);
    if (pCameraHolder == nullptr) return;

    pQueues = nullptr;
    queueSet = kNoQueueSet;
    viewport.bounds = pCameraHolder->viewport.bounds;
    if (hasDrawLists) SortDrawEntries();
    drawListIndex = static_cast<u8>(1 - drawListIndex);
    drawLists[drawListIndex].count = 0;

    const agl::lyr::Layer& caster = *pCameraHolder;
    const bool hidden = NN_UTIL_HAS_ANY(caster.targetFlags, agl::lyr::LayerTargetFlag::StartTexture) && caster.pStartTexture != nullptr;
    const bool drawn = draw && caster.isDrawn != 0 && !hidden;
    WriteSceneView(drawn ? copy : kCurrentCopy);
    if (pCameraHolder->pRenderer->recordsLists != 1) {
        for (u32 i = 0; i < cameraCount; ++i) GetCamera(i).flags46a = GetCamera(i).flags46a | agl::ViewCameraFlag::Used;
    }

    pViewport528 = &viewport;
    flags |= Flag_Started;
    if (drawn) {
        flags54dc |= Flag54dc_Phases | Flag54dc_Unk3;
        const u16 casterFlags = nn::util::ToUnderlying(pCameraHolder->state);
        if ((casterFlags & nn::util::ToUnderlying(agl::lyr::LayerState::Unk15)) != 0 &&
            (casterFlags & nn::util::ToUnderlying(agl::lyr::LayerState::Unk2)) == 0) {
            flags54dc |= Flag54dc_Unk7;
        } else {
            flags54dc &= static_cast<u16>(~Flag54dc_Unk7);
        }
    }
    for (RenderPassEntry& pass : passes) {
        pass.out = 0;
        pass.flags = pass.flags & ~RenderPassEntryFlag::On;
    }
    smallBlock.flags = (smallBlock.flags & ~kClusterFlag_NoDraw) | (draw ? 0u : kClusterFlag_NoDraw);
    frame = GetFrameNumber();
    eventIndex = NoEvent;
}

}  // namespace gsys
