#include "agl/agl_DrawHolder.h"
#include "agl/agl_GameLayer.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_Layer.h"
#include "agl/agl_ComputeList.h"
#include "agl/agl_WindowBlit.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"

// The end of the frame's recording: the lists of all layers in their order

namespace agl::lyr {

namespace {

constexpr s32 kLateSortKey = 0x10000;   // the first key of the lists after a split
constexpr s32 kMaxListsTogether = 0x40;

/// A heap sort by key (as the engine's: lists of the same key end up as there). Indices from 1
class ListHeap {
public:
    ListHeap(LayerList** ppLists_, s32 count_) : ppLists(ppLists_), count(count_) {}

    void Sort() {
        if (count <= 1) return;
        for (s32 i = count / 2; i >= 1; --i) Sift(At(i), i, count);
        for (s32 last = count; last >= 2; --last) {
            LayerList* pList = At(last);
            At(last) = At(1);
            Sift(pList, 1, last - 1);
        }
    }

private:
    LayerList*& At(s32 index) { return ppLists[index - 1]; }
    void Sift(LayerList* pList, s32 hole, s32 last) {
        for (s32 child = hole * 2; child <= last; child = hole * 2) {
            if (child < last && At(child)->sortKey < At(child + 1)->sortKey) ++child;
            if (pList->sortKey >= At(child)->sortKey) break;
            At(hole) = At(child);
            hole = child;
        }
        At(hole) = pList;
    }

    LayerList** ppLists;
    s32 count;
};

}  // namespace

void LayerDisplay::CopySorted() {
    calledCount = 0;
    ListHeap(ppSorted, sortedCount).Sort();
    for (s32 i = 0; i < sortedCount; ++i) {
        const LayerList& list = *ppSorted[i];
        if (!NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::HasCommands)) continue;
        const u32 slot = static_cast<u32>(calledCount);
        LayerList& called = pCalled[slot < calledLimit ? slot : 0u];
        called.CopyRecorded(list);
        const s32 index = __atomic_fetch_add(&calledCount, 1, __ATOMIC_ACQ_REL);
        if (index < calledCapacity) ppCalled[index] = &called;
    }
    // A list held on past its frame keeps its thread's command slot
    for (u32 i = static_cast<u32>(calledCount); i < calledLimit; ++i) pCalled[i].recorded.Reset();
}

void LayerDisplay::CallEachList(DrawHolder& holder, s32 split) {
    const bool isSplit = NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::SplitLists);
    for (s32 i = 0, count = calledCount; i < count; ++i) {
        LayerList* pList = ppCalled[i];
        if (NN_UTIL_HAS_ANY(pList->flags, agl::lyr::CommandListFlag::Submitted)) {
            const bool isLast = isSplit && (split == calledCount || split == i);
            SubmitLayerList(pList, holder.jobKind, isLast, false);
        } else {
            CallLayerLists(holder.GetJobHolder(), &pList, 1);
        }
        if (NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::FinishEachList)) WaitForHolder(&holder);
    }
}

void LayerDisplay::CallTogether(DrawHolder& holder, s32 split) {
    const s32 count = calledCount;
    if (count == 0) return;
    LayerList* pLists[kMaxListsTogether];
    if (count > kMaxListsTogether) engine::Fatal("agl::lyr::LayerDisplay::CallTogether: more lists than the engine's array holds");
    for (s32 i = 0; i < count; ++i) pLists[i] = ppCalled[i];
    if (!NN_UTIL_HAS_ANY(ppCalled[0]->flags, agl::lyr::CommandListFlag::Submitted)) {
        CallLayerLists(holder.GetJobHolder(), pLists, count);
        return;
    }
    const bool isSplit = NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::SplitLists);
    driver::DriverQueues::SubmitLists(holder.jobKind, pLists, split == count ? count : split + 1, isSplit, false);
    if (split >= count) return;
    driver::DriverQueues::SubmitLists(holder.jobKind, pLists + split + 1, count - (split + 1), isSplit, false);
}

void LayerDisplay::CallLists(DrawHolder& holder, bool sorts) {
    if (sorts) CopySorted();
    constexpr LayerDisplayFlag kSubmit = LayerDisplayFlag::SubmitsLists | LayerDisplayFlag::SubmitBefore;
    if (NN_UTIL_HAS_ALL(flags, kSubmit) || NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::SubmitAlways)) {
        GetDriverQueues().Submit(holder, false, false);
    }
    s32 split = calledCount;
    if (NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::SplitLists) && NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::SplitAtLateList)) {
        for (s32 i = 0; i < calledCount; ++i) {
            if (ppCalled[i]->sortKey < kLateSortKey) continue;
            split = i;
            break;
        }
    }
    if (NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::CallTogether)) {
        CallTogether(holder, split);
    } else {
        CallEachList(holder, split);
    }
    if (NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::FinishLists)) WaitForHolder(&holder);
}

void LayerDisplay::EndLists() {
    const RenderTargetColor* pTarget = renderBuffer.GetRenderTargetColor(0);
    if (pTarget == nullptr) return;
    auto& blit = reinterpret_cast<WindowBlit&>(windowBlit);
    blit.isFlipped = isBlitFlipped;
    blit.virtualSize[0] = renderBuffer.GetVirtualWidth();
    blit.virtualSize[1] = renderBuffer.GetVirtualHeight();
    for (s32 i = 0; i < 4; ++i) blit.physicalArea[i] = renderBuffer.GetPhysicalArea()[i];
    blitSource.Show(pTarget->texture, blitSource.GetMipLevel(), blitSource.GetLayer());
    flags = flags | LayerDisplayFlag::OwnWindowBlit;
}

void TargetBegin::Begin() {
    if ((isBegun & 1) != 0) return;
    record::BeginTargets(*pBuffer, *pHolder, 0);
    isBegun = 1;
}

void LayerRenderer::CallLists(DrawHolder& holder, u32 display) {
    const bool isCalled = frameInterval == 0 ? frame == 0 : frame % frameInterval == 0;
    if (!isCalled) return;
    if (recordsLists == 1) {
        if (NN_UTIL_HAS_ANY(flags, LayerRendererFlag::Restart)) {
            flags = flags & ~LayerRendererFlag::Restart;
            RestartLayerDisplay(&GetDisplay(display));
        }
        GetDisplay(display).CallLists(holder, NN_UTIL_HAS_ANY(flags, LayerRendererFlag::SortLists));
    } else {
        DrawLayerDisplay(&GetDisplay(display), holder);
    }
    GetDisplay(display).EndLists();
    flags = flags & ~LayerRendererFlag::Unk7;
}

}  // namespace agl::lyr
