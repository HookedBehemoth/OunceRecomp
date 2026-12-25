#pragma once

#include "agl/agl_OcclusionQuery.h"
#include "engine/engine_Boundary.h"
#include "gsys/gsys_ColorCopy.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_OffsetList.h"

namespace gsys {

/// What a listener of the pipeline is called with: an engine function object (a delegate), here mostly the kind that
/// calls a member function of an object
struct GUEST_CLASS(vt_pipeline_callback_a, vt_pipeline_callback_b, vt_pipeline_callback_dynres, vt_pipeline_callback_c,
                   vt_pipeline_callback_d, vt_pipeline_callback_e, vt_pipeline_callback_f) PipelineCallback {
    const void* pFunctions = nullptr;
    void* pObject = nullptr;           // +0x08
    const void* pMember = nullptr;     // +0x10: the member function

    /// Any callback, as the game calls it
    GUEST_VIRTUAL(0x0) void Invoke(const void* pEvent) const;
    /// The members libs translates, called here; false: not one of them
    bool InvokeTranslated(const ColorCopyEvent& event) const;
};

/// The pipeline's listener (RenderPipeline::pListener): hands the points of a view's drawing on to those who asked for
/// them, and draws the occlusion queries between
struct PipelineListener {
    /// In the order of the lists
    enum Call : u32 {
        Call_ViewEvent,
        Call_FrameEvent,
        Call_CameraWritten,
        Call_Prepare,
        Call_Draw,
        Call_SceneLayers,
        Call_Effects,
        Call_Last,
        Call_DrawEnd,
    };
    /// The point of Call_Draw with the late queries (after the scene's colors)
    static constexpr s32 Point_LateQueries = 0x10;

    agl::OcclusionQueryContext queries;

    /// A point of a view's drawing (Call_Prepare and the later calls)
    void Send(Call call, agl::DrawHolder& holder, s32 point, RenderPipeline& pipeline, RmViewRecord& view);
    /// lyr_hook_48_scene_env: an event of a view (RenderPipelineListener::Event_*)
    void SendViewEvent(u32 event, RenderPipeline& pipeline, RmViewRecord& view);
    /// lyr_hook_88: the view's camera is written
    void SendCameraWritten(RmViewRecord& view, RenderPipeline& pipeline);

private:
    bool IsOn() const { return NN_UTIL_HAS_ANY(queries.status, agl::OcclusionQueryStatus::On); }
};

/// The pipeline's; null: none
PipelineListener* GetPipelineListener(RenderPipeline& pipeline);

/// Who listens to a call: called with the mutex held
struct CallListenerSlot {
    u8 reserved00[8] = {};
    PipelineCallback callback;   // +0x08
};

/// The listeners of one of the pipeline listener's calls
struct CallListeners {
    sead::OffsetList<CallListenerSlot> slots{};   // +0x00
    nn::os::MutexType mutex;      // +0x18
    u8 reserved38[0x18] = {};

    template <typename Function>
    void ForEach(Function function) {
        nn::os::LockMutex(&mutex);
        for (const CallListenerSlot* pSlot : slots) function(pSlot->callback);
        nn::os::UnlockMutex(&mutex);
    }
};
static_assert(NN_OFFSETOF(CallListeners, mutex) == 0x18);
static_assert(sizeof(CallListeners) == 0x50);

/// The engine's listeners, by PipelineListener::Call
__attribute__((weak)) extern CallListeners s_PipelineListeners[];

}  // namespace gsys
