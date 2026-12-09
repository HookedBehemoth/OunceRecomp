// The entries of the submits (hr_host.h)
#include "agl/agl_ComputeList.h"
#include "agl/agl_DisplayFrame.h"
#include "agl/agl_GpuEvent.h"
#include "gsys/gsys_RenderPipeline.h"
#include "hr_host.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

namespace {
agl::DrawHolder& Holder(void* holder) { return *static_cast<agl::DrawHolder*>(holder); }
}  // namespace

SPINE_ENTRY void hr_host_spine_submit_end_compute_list(void* holder) { agl::EndComputeList(Holder(holder)); }

static_assert(sizeof(agl::SubmitCounts) == 12 * sizeof(uint32_t));
SPINE_ENTRY void hr_host_spine_submit_counts(uint32_t counts[12]) { __builtin_memcpy(counts, &agl::g_SubmitCounts, sizeof agl::g_SubmitCounts); }

SPINE_ENTRY void hr_host_spine_primary_gate(void) { agl::GetGraphicsDevice().BeginPrimaryGate(); }
SPINE_ENTRY void hr_host_spine_primary_signal(void) { agl::GetGraphicsDevice().SignalPrimaryEvent(); }
SPINE_ENTRY void* hr_host_spine_list_end(void* recorder, void* holder, int32_t index) {
    return &static_cast<agl::lyr::ListRecorder*>(recorder)->End(Holder(holder), index);
}
SPINE_ENTRY void hr_host_spine_window_init_buffers(void* window, void* heap) {
    static_cast<agl::BlitWindow*>(window)->InitBuffers(heap);
}
