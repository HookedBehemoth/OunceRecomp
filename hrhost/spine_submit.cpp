// The entries of the submits (hr_host.h)
#include "agl/agl_ComputeList.h"
#include "agl/agl_DisplayFrame.h"
#include "agl/agl_GpuEvent.h"
#include "gsys/gsys_RenderPipeline.h"
#include "hr_host.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))


static_assert(sizeof(agl::SubmitCounts) == 12 * sizeof(uint32_t));
SPINE_ENTRY void hr_host_spine_submit_counts(uint32_t counts[12]) { __builtin_memcpy(counts, &agl::g_SubmitCounts, sizeof agl::g_SubmitCounts); }

SPINE_ENTRY void hr_host_spine_window_init_buffers(void* window, void* heap) {
    static_cast<agl::BlitWindow*>(window)->InitBuffers(heap);
}
