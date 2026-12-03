// The entries of the submits (hr_host.h)
#include "agl/agl_ComputeList.h"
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
