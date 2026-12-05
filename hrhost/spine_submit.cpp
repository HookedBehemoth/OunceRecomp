// The entries of the submits (hr_host.h)
#include "agl/agl_ComputeList.h"
#include "agl/agl_DisplayFrame.h"
#include "agl/agl_GpuEvent.h"
#include "gsys/gsys_RenderPipeline.h"
#include "hr_host.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

namespace {
agl::GpuJobs& Jobs(void* jobs) { return *static_cast<agl::GpuJobs*>(jobs); }
agl::DrawHolder& Holder(void* holder) { return *static_cast<agl::DrawHolder*>(holder); }
}  // namespace

SPINE_ENTRY void hr_host_spine_submit_end_list(void* jobs, void* holder, uint32_t kind, int32_t list, uint32_t now) {
    Jobs(jobs).EndList(Holder(holder), kind, list, (now & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_submit_end_compute_list(void* holder) { agl::EndComputeList(Holder(holder)); }
SPINE_ENTRY void hr_host_spine_submit_holder(void* jobs, void* holder, uint32_t flushes, uint32_t finishes) {
    Jobs(jobs).Submit(Holder(holder), (flushes & 1) != 0, (finishes & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_submit_lists(uint32_t kind, void* lists, int32_t count, uint32_t flushes, uint32_t finishes) {
    agl::GetGpuJobs().SubmitLists(kind, static_cast<agl::lyr::LayerList**>(lists), count, (flushes & 1) != 0, (finishes & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_submit_waiting(void* jobs) { Jobs(jobs).SubmitWaiting(); }

static_assert(sizeof(agl::SubmitCounts) == 12 * sizeof(uint32_t));
SPINE_ENTRY void hr_host_spine_submit_counts(uint32_t counts[12]) { __builtin_memcpy(counts, &agl::g_SubmitCounts, sizeof agl::g_SubmitCounts); }

SPINE_ENTRY void hr_host_spine_submit_list(uint32_t kind, void* list, uint32_t flushes, uint32_t finishes) {
    const auto* pList = static_cast<const agl::lyr::LayerList*>(list);
    agl::GetGpuJobs().SubmitLists(kind, &pList, 1, (flushes & 1) != 0, (finishes & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_primary_gate(void) { agl::GetGraphicsDevice().BeginPrimaryGate(); }
SPINE_ENTRY void hr_host_spine_primary_signal(void) { agl::GetGraphicsDevice().SignalPrimaryEvent(); }
SPINE_ENTRY void hr_host_spine_frame_present(void* frame) { static_cast<agl::DisplayFrame*>(frame)->Present(); }
SPINE_ENTRY void hr_host_spine_frame_timestamps(void* frame) { static_cast<agl::DisplayFrame*>(frame)->ReadGpuTimestamps(); }
SPINE_ENTRY void hr_host_spine_window_recreate(void* window) { static_cast<agl::BlitWindow*>(window)->RecreateIfDirty(); }
SPINE_ENTRY void hr_host_spine_window_interval(void* window, uint32_t interval) {
    static_cast<agl::BlitWindow*>(window)->SetPresentInterval(static_cast<uint8_t>(interval));
}
SPINE_ENTRY void hr_host_spine_window_active_textures(void* window, uint32_t count) {
    static_cast<agl::BlitWindow*>(window)->SetNumActiveTextures(static_cast<uint8_t>(count));
}
SPINE_ENTRY void hr_host_spine_event_signal(void* event, void* holder) {
    static_cast<agl::ListEvent*>(event)->Signal(Holder(holder));
}
SPINE_ENTRY void hr_host_spine_event_wait(void* event, void* holder) {
    static_cast<agl::ListEvent*>(event)->Wait(Holder(holder));
}
SPINE_ENTRY void hr_host_spine_submit_waiting_and_handle(void* queue, const uint64_t* handle) {
    agl::GetGpuJobs().SubmitWaitingAndHandle(queue, handle);
}
SPINE_ENTRY void hr_host_spine_conservative_raster(const void* manager, void* holder, uint32_t mode, uint32_t bits) {
    static_cast<const agl::RenderManager*>(manager)->SetConservativeRaster(Holder(holder), mode, bits);
}
SPINE_ENTRY void hr_host_spine_set_recording_mode(void* holder, uint32_t mode) {
    Holder(holder).SetRecordingMode(static_cast<uint8_t>(mode));
}
SPINE_ENTRY void hr_host_spine_wait_view_depth(const void* config, void* holder, uint32_t view_index) {
    static_cast<const gsys::RenderPassConfig*>(config)->WaitDepthEvent(Holder(holder), view_index);
}
SPINE_ENTRY uint32_t hr_host_spine_list_end_commands(void* list) {
    return static_cast<agl::lyr::LayerList*>(list)->EndRecordedCommands();
}
SPINE_ENTRY void* hr_host_spine_list_end(void* recorder, void* holder, int32_t index) {
    return &static_cast<agl::lyr::ListRecorder*>(recorder)->End(Holder(holder), index);
}
SPINE_ENTRY void hr_host_spine_frame_submit_present(void* frame) {
    static_cast<agl::DisplayFrame*>(frame)->SubmitPresent();
}
SPINE_ENTRY void hr_host_spine_frame_end_wait_gate(void* frame) {
    static_cast<agl::DisplayFrame*>(frame)->EndWaitAndGate();
}
SPINE_ENTRY void hr_host_spine_frame_wait_acquire(void* frame) {
    static_cast<agl::DisplayFrame*>(frame)->WaitPresentAcquire();
}
SPINE_ENTRY uint32_t hr_host_spine_cmdbuf_begin(void* list, const void* label) {
    return static_cast<agl::lyr::LayerList*>(list)->BeginImmediate(label) ? 1u : 0u;
}
SPINE_ENTRY void hr_host_spine_immediate_end(void* holder, uint64_t* command_used, uint64_t* control_used, uint32_t waits) {
    static_cast<agl::DrawHolder*>(holder)->EndImmediate(command_used, control_used, (waits & 1u) != 0);
}
SPINE_ENTRY void hr_host_spine_frame_proc_draw(void* frame) {
    static_cast<agl::DisplayFrame*>(frame)->ProcDraw();
}
SPINE_ENTRY void hr_host_spine_window_init_buffers(void* window, void* heap) {
    static_cast<agl::BlitWindow*>(window)->InitBuffers(heap);
}
SPINE_ENTRY int32_t hr_host_spine_jobs_begin_list(void* jobs, void* holder, uint32_t kind, int32_t sort_key) {
    return static_cast<agl::GpuJobs*>(jobs)->BeginList(*static_cast<agl::DrawHolder*>(holder), kind, sort_key, true);
}
SPINE_ENTRY void hr_host_spine_jobs_begin_head(void* jobs, void* holder) {
    static_cast<agl::GpuJobs*>(jobs)->BeginHead(static_cast<agl::DrawHolder*>(holder));
}
