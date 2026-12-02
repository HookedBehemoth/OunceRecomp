// The libs/ test of the view work: gsys::RenderPipeline::RunViewWork (gsys_RenderPipelineViewWork.cpp) against emu.py's
// runs of job_scheduler's loop 0x80081140. The call log, the claim counters and the views' block copies are compared
// exactly, the copies' words as floats within a tolerance (libs_compare.h; the clock phases).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"
#include "port/tests/libs_compare.h"

namespace {
struct Entry { uint32_t id, a, b; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
gsys::RenderPipeline* g_pipeline;
uint32_t g_frame;
uint32_t view_index(const gsys::RmViewRecord& v) { return (uint32_t)(&v - g_pipeline->pViews); }
struct Item final : gsys::ViewWorkItem {
    uint32_t index = 0;
    void RunView(gsys::RmViewRecord& v) override { g_log.push_back({0, index, view_index(v)}); }
};
template <class T> bool get(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace

namespace gsys {
u32 GetViewFrameCounter() { return g_frame; }
void RenderPipeline::FinishViewWork(RmViewRecord& v) { g_log.push_back({2, view_index(v), 0}); }
}  // namespace gsys
namespace nn::os {
void YieldThread() { g_log.push_back({1, 0, 0}); }
}  // namespace nn::os

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    uint32_t n = 0, differ = 0, inexact = 0;
    if (!f || !get(f, n)) return 2;
    auto pipeline = std::make_unique<gsys::RenderPipeline>();
    auto views = std::make_unique<gsys::RmViewRecord[]>(3);
    g_pipeline = pipeline.get();
    for (uint32_t c = 0; c < n; c++) {
        int32_t h[2];
        uint32_t lim[3], vw[3][4], claims[5], own[8], nl, after[5];
        if (!get(f, h) || !get(f, lim) || !get(f, pipeline->clocks) || !get(f, vw) || !get(f, claims) || !get(f, own) || !get(f, nl)) return 2;
        std::vector<Entry> want(nl);
        for (Entry& e : want)
            if (!get(f, e)) return 2;
        std::vector<uint32_t> engine(0x600 / 4), copy(0x600 / 4);
        if (!get(f, after) || std::fread(engine.data(), 0x600, 1, f) != 1) return 2;
        gsys::ViewPhaseClaim counters[5];
        for (int k = 0; k < 5; k++) counters[k].work = claims[k];
        gsys::ViewWorkItem base;
        Item items[8];
        gsys::ViewWorkItem* list[8];
        for (uint32_t k = 0; k < 8; k++) items[k].index = k, list[k] = own[k] ? static_cast<gsys::ViewWorkItem*>(&items[k]) : &base;
        gsys::RenderViewCamera cameras[3];
        agl::UniformBlockMember members[3][16] = {};
        agl::UniformBlockLayout layouts[3];
        for (int v = 0; v < 3; v++) {
            members[v][3].offset = vw[v][2], members[v][15].offset = vw[v][3];
            layouts[v].pMembers = members[v];
            cameras[v].viewBlock.SetLayout(&layouts[v]);
            cameras[v].viewBlock.SetCpuAddress(copy.data() + 0x80 * v);
            views[v].viewSlot = (uint8_t)vw[v][0], views[v].flags54dc = (uint16_t)vw[v][1], views[v].pCameras = &cameras[v];
        }
        pipeline->viewCount = h[0], pipeline->pViews = views.get(), pipeline->workItemCount = h[1], pipeline->ppWorkItems = list;
        pipeline->claimLimit = lim[0], pipeline->pClaims = counters, pipeline->pObject32f0 = lim[1] ? reinterpret_cast<gsys::ViewWorkEnd*>(&counters) : nullptr;
        g_frame = lim[2];
        g_log.clear();
        pipeline->RunViewWork();
        bool ok = g_log == want;
        for (int k = 0; k < 5; k++) ok = ok && counters[k].work == after[k];
        const int r = libs_compare::compare(copy, engine);
        if (!ok || r == 2) {
            if (differ++ < 5) std::printf("case %u: log %zu/%zu, copies %d\n", c, g_log.size(), want.size(), r);
        } else inexact += r == 1;
    }
    libs_compare::summary(n, differ, inexact);
    return differ ? 1 : 0;
}
