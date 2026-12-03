// The pipeline's listener
#include "gsys/gsys_PipelineListener.h"

#include "engine/engine_Calls.h"
#include "gsys/gsys_BeforeWater.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_OffsetList.h"

namespace gsys {

namespace {

struct ViewEvent {
    RenderPipeline* pPipeline = nullptr;
    RmViewRecord* pView = nullptr;
    u32 event = 0;
    s32 kind = 0;
};

struct CameraEvent {
    RenderPipeline* pPipeline = nullptr;
    RmViewRecord* pView = nullptr;
    s32 kind = 0;
};

/// What a listener is called with: a function object, here the kind that calls a member function of an object
struct Callback {
    const void* pFunctions = nullptr;
    void* pObject = nullptr;           // +0x08
    const void* pMember = nullptr;     // +0x10: the member function

    /// Any callback, as the game calls it
    void Invoke(const void* pEvent) const {
        constexpr usize kVirtual_Invoke = 0;
        engine::GetCalls().delegate_invoke(engine::GetVirtual(this, kVirtual_Invoke), this, pEvent);
    }
    bool InvokeTranslated(const ColorCopyEvent& event) const;
};

/// The members that are translated: called here
bool Callback::InvokeTranslated(const ColorCopyEvent& event) const {
    const engine::Addresses& game = engine::GetAddresses();
    if (pFunctions != game.pMemberCallbackVirtuals) return false;
    auto& pass = *static_cast<ColorCopyPass*>(pObject);
    if (pMember == game.pScenePrepare) {
        pass.Prepare(event);
    } else if (pMember == game.pSceneBeforeWater) {
        DrawBeforeWater(pass, reinterpret_cast<const BeforeWaterEvent&>(event));
    } else if (pMember == game.pSceneEnd) {
        pass.DrawEnd(event);
    } else if (pMember == game.pScenePhase && event.kind == ColorCopyEvent::Kind_View) {
        pass.DrawPhase(event);
    } else if (pMember == game.pSceneColorCopy && !pass.IsCapturing()) {
        pass.Handle(event);
    } else {
        return false;
    }
    return true;
}

/// Who listens to a call: called with the mutex held
struct CallListeners {
    struct Slot {
        u8 unk00[8] = {};
        Callback callback;   // +0x08
    };

    sead::ListNode head{};        // +0x00
    s32 count = 0;                // +0x10
    s32 nodeOffset = 0;           // +0x14: of the node in its slot
    nn::os::MutexType mutex;      // +0x18
    u8 unk38[0x18] = {};

    template <typename Function>
    void ForEach(Function function);
};
static_assert(NN_OFFSETOF(CallListeners, nodeOffset) == 0x14);
static_assert(NN_OFFSETOF(CallListeners, mutex) == 0x18);
static_assert(sizeof(CallListeners) == 0x50);

template <typename Function>
void CallListeners::ForEach(Function function) {
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&mutex);
    for (sead::ListNode* pNode = head.next; pNode != &head; pNode = pNode->next) {
        function(reinterpret_cast<const Slot*>(reinterpret_cast<u8*>(pNode) - nodeOffset)->callback);
    }
    calls.unlock_mutex(&mutex);
}

CallListeners& GetListeners(PipelineListener::Call call) {
    return static_cast<CallListeners*>(const_cast<void*>(engine::GetAddresses().pPipelineListeners))[call];
}

}  // namespace

PipelineListener* GetPipelineListener(RenderPipeline& pipeline) {
    return reinterpret_cast<PipelineListener*>(pipeline.pListener);
}

void PipelineListener::Send(Call call, agl::DrawHolder& holder, s32 point, RenderPipeline& pipeline, RmViewRecord& view) {
    if (!IsOn()) return;
    const auto& queryView = reinterpret_cast<const agl::OcclusionDepthView&>(view);
    if (call == Call_Last && point == 0) queries.ShowQueries(holder, queryView);

    ColorCopyEvent event;
    event.pHolder = &holder;
    event.pPipeline = &pipeline;
    event.pView = &view;
    event.phase = point;
    event.kind = queries.eventKind;
    GetListeners(call).ForEach([&](const Callback& callback) {
        if (!callback.InvokeTranslated(event)) callback.Invoke(&event);
    });

    if (call == Call_Draw && point == Point_LateQueries) queries.DrawLateQueries(holder, queryView);
}

void PipelineListener::SendViewEvent(u32 viewEvent, RenderPipeline& pipeline, RmViewRecord& view) {
    if (!IsOn()) return;
    agl::OcclusionQuerySet* pSet = queries.pQuerySet;
    if (viewEvent == RenderPipelineListener::Event_BiasesSet && pSet != nullptr &&
        (pSet->flags & agl::OcclusionQuerySet::Flag_Camera) != 0) {
        static_assert(sizeof(EnvItemCamera) == sizeof(agl::OcclusionQueryView));
        auto& camera = reinterpret_cast<EnvItemCamera&>(pSet->views.get(view.viewSlot));
        const RenderViewCamera& viewCamera = *view.pCameras;
        camera.Update(pSet->blockCopy, viewCamera.viewMatrix, viewCamera.frustum.projection);
    }

    const ViewEvent event{&pipeline, &view, viewEvent, queries.eventKind};
    GetListeners(Call_ViewEvent).ForEach([&](const Callback& callback) { callback.Invoke(&event); });
}

void PipelineListener::SendCameraWritten(RmViewRecord& view, RenderPipeline& pipeline) {
    if (!IsOn()) return;
    const CameraEvent event{&pipeline, &view, queries.eventKind};
    GetListeners(Call_CameraWritten).ForEach([&](const Callback& callback) { callback.Invoke(&event); });
}

}  // namespace gsys
