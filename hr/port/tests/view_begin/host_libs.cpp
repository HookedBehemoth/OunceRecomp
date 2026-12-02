// The libs/ test of the frame's view start: gsys::RenderPipeline::BeginViews (gsys_RenderPipelineViewWork.cpp) against
// emu.py's runs of job_calc_runner 0x8009a514..0x8009a658. All compared exactly.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"

namespace {
struct Entry { uint32_t a, b; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
gsys::RmViewRecord* g_views;
struct Item final : gsys::ViewWorkItem {
    uint32_t index = 0;
    void BeginView(gsys::RmViewRecord& v) override { g_log.push_back({index, (uint32_t)(&v - g_views)}); }
};
template <class T> bool get(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    uint32_t n = 0, differ = 0;
    if (!f || !get(f, n)) return 2;
    auto pipeline = std::make_unique<gsys::RenderPipeline>();
    auto views = std::make_unique<gsys::RmViewRecord[]>(4);
    auto records = std::make_unique<gsys::ViewCameraHolder[]>(4);
    g_views = views.get();
    for (uint32_t c = 0; c < n; c++) {
        int32_t h[2];
        struct View { uint32_t slot, flags; int32_t priority; uint32_t flags8e9; } vw[4];
        uint32_t own[6], in[3], out[3], flags[4], nl;
        if (!get(f, h) || !get(f, vw) || !get(f, own) || !get(f, in) || !get(f, out) || !get(f, flags) || !get(f, nl)) return 2;
        std::vector<Entry> want(nl);
        for (Entry& e : want)
            if (!get(f, e)) return 2;
        gsys::ViewWorkItem base;
        Item items[6];
        gsys::ViewWorkItem* list[6];
        for (uint32_t k = 0; k < 6; k++) items[k].index = k, list[k] = own[k] ? static_cast<gsys::ViewWorkItem*>(&items[k]) : &base;
        for (int k = 0; k < 4; k++) {
            views[k].viewSlot = (uint8_t)vw[k].slot, views[k].flags54dc = (uint16_t)vw[k].flags;
            records[k].priority = vw[k].priority, records[k].flags8e9 = (uint8_t)vw[k].flags8e9;
            views[k].pCameraHolder = &records[k];
        }
        pipeline->viewCount = h[0], pipeline->pViews = views.get(), pipeline->workItemCount = h[1], pipeline->ppWorkItems = list;
        pipeline->viewMask = in[0], pipeline->primaryView = (int8_t)in[1], pipeline->unk3208 = in[2];
        g_log.clear();
        pipeline->BeginViews();
        bool ok = g_log == want && pipeline->viewMask == out[0] && (uint8_t)pipeline->primaryView == out[1] && pipeline->gatherCount == out[2];
        for (int k = 0; k < 4; k++) ok = ok && views[k].flags54dc == flags[k];
        if (!ok && differ++ < 5)
            std::printf("case %u: mask %x/%x primary %x/%x log %zu/%zu\n", c, pipeline->viewMask, out[0], (uint8_t)pipeline->primaryView, out[1],
                        g_log.size(), want.size());
    }
    std::printf("%u cases, %u differ\n", n, differ);
    return differ != 0;
}
