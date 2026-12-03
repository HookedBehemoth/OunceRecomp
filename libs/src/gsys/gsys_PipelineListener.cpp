// The pipeline's listener
#include "gsys/gsys_PipelineListener.h"

#include "engine/engine_Calls.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_OffsetList.h"

namespace gsys {

namespace {

/// Who listens to a call: called with the mutex held
struct CallListeners {
    struct Slot {
        u8 unk00[8] = {};
        void* pFunctions = nullptr;   // +0x08: the function object itself begins here, with its functions
    };

    sead::ListNode head{};        // +0x00
    s32 count = 0;                // +0x10
    s32 nodeOffset = 0;           // +0x14: of the node in its slot
    nn::os::MutexType mutex;      // +0x18
    u8 unk38[0x18] = {};

    void Invoke(const ColorCopyEvent& event);
};
static_assert(NN_OFFSETOF(CallListeners, nodeOffset) == 0x14);
static_assert(NN_OFFSETOF(CallListeners, mutex) == 0x18);
static_assert(sizeof(CallListeners) == 0x50);

void CallListeners::Invoke(const ColorCopyEvent& event) {
    constexpr usize kVirtual_Invoke = 0;
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&mutex);
    for (sead::ListNode* pNode = head.next; pNode != &head; pNode = pNode->next) {
        auto& slot = *reinterpret_cast<Slot*>(reinterpret_cast<u8*>(pNode) - nodeOffset);
        calls.delegate_invoke(engine::GetVirtual(&slot.pFunctions, kVirtual_Invoke), &slot.pFunctions, &event);
    }
    calls.unlock_mutex(&mutex);
}

}  // namespace

void PipelineListener::Send(Call call, agl::DrawHolder& holder, s32 point, RenderPipeline& pipeline, RmViewRecord& view) {
    if ((queries.status & agl::OcclusionQueryContext::Status_On) == 0) return;
    const auto& queryView = reinterpret_cast<const agl::OcclusionDepthView&>(view);
    if (call == Call_Last && point == 0) queries.ShowQueries(holder, queryView);

    ColorCopyEvent event;
    event.pHolder = &holder;
    event.pPipeline = &pipeline;
    event.pView = &view;
    event.phase = point;
    event.kind = queries.eventKind;
    auto* pLists = static_cast<CallListeners*>(const_cast<void*>(engine::GetAddresses().pPipelineListeners));
    pLists[call].Invoke(event);

    if (call == Call_Draw && point == Point_LateQueries) queries.DrawLateQueries(holder, queryView);
}

}  // namespace gsys
