#include "ounce/ounce_RenderLists.h"

#include <cstring>

#include "hos.h"
#include "renderer.h"

namespace {

thread_local uint32_t tl_kind = 0;
thread_local uint32_t tl_load_kind = 0;

struct JobTls {
    int active = 0;
    int tagged = 0;
    uint64_t ctx = 0;
    uint64_t drawctx = 0;
    uint64_t key = 0;
    uint64_t view = 0;
    uint64_t pass = 0;
};

thread_local JobTls tl_job;
thread_local uint64_t tl_cmd = 0;
thread_local uint64_t tl_view_arg = 0;

int EngJobsBegin(uint64_t cmd) {
    if (!tl_job.active || tl_job.tagged) return 0;
    tl_job.tagged = 1;
    tl_cmd = cmd;
    const uint64_t v = tl_view_arg;
    tl_view_arg = 0;
    if (hos_guest_range(tl_job.ctx + 0x30, 0x10)) {
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(tl_job.ctx + 0x30));
        const uint64_t arr = *reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(tl_job.ctx + 0x38));
        if (v >= arr && v < arr + static_cast<uint64_t>(cnt) * 0xe0 && (v - arr) % 0xe0 == 0 &&
            hos_guest_range(v, 0xe0)) {
            tl_job.view = v;
        }
    }
    return 1;
}

}  // namespace

extern "C" {

void gpu_name_next_list(uint32_t kind, uint32_t load_kind) {
    tl_kind = kind + 1;
    tl_load_kind = load_kind;
}

void gpu_classify(Ctx* c, gpu_list_info* info) {
    info->lr = c->x[30];
    info->fp = c->x[29];
    info->kind = tl_kind ? tl_kind - 1 : GPU_LIST_PACKET;
    if (info->kind == GPU_LIST_LOAD) info->load_kind = tl_load_kind;
    tl_kind = 0;
}

void eng_jobs_set_view(uint64_t view) { tl_view_arg = view; }

int ounce_eng_jobs_active(void) { return tl_job.active; }

void ounce_eng_jobs_enter(uint64_t ctx, uint64_t drawctx, uint64_t key, uint64_t pass) {
    std::memset(&tl_job, 0, sizeof tl_job);
    tl_job.active = 1;
    tl_job.ctx = ctx;
    tl_job.drawctx = drawctx;
    tl_job.key = key;
    tl_job.pass = pass;
}

void ounce_eng_jobs_exit(void) { tl_job.active = 0; }

uint64_t eng_jobs_current(uint64_t* view) {
    if (!tl_job.active || !tl_job.tagged) return 0;
    if (view) *view = tl_job.view;
    return tl_cmd;
}

uint64_t eng_jobs_drawctx(void) { return tl_job.active ? tl_job.drawctx : 0; }
uint64_t eng_jobs_pass(void) { return tl_job.active ? tl_job.pass : 0; }

int game_job_list(uint64_t cmd, uint64_t* key, uint64_t* view) {
    if (!EngJobsBegin(cmd)) return 0;
    *key = tl_job.key;
    *view = tl_job.view;
    return 1;
}

}  // extern "C"

namespace ounce {

void NameLayerList() { gpu_name_next_list(GPU_LIST_LAYER, 0); }
void NameComputeList() { gpu_name_next_list(GPU_LIST_COMPUTE, 0); }
void NameGateList() { gpu_name_next_list(GPU_LIST_GATE, 0); }
void NameHeadList() { gpu_name_next_list(GPU_LIST_HEAD, 0); }
void NameImmediateList() { gpu_name_next_list(GPU_LIST_IMMEDIATE, 0); }
void NameLoadList(u32 kind) { gpu_name_next_list(GPU_LIST_LOAD, kind); }

void NameJobList(const void* pKeyRecord) {
    gpu_name_next_list(GPU_LIST_JOB, 0);
    eng_jobs_set_view(reinterpret_cast<uint64_t>(pKeyRecord));
}

}  // namespace ounce
