// The libs side of the calc's jobs: gsys::RenderPipelineManager::RunCalcJobs, ModelGroup::UpdateFrame,
// RenderPipeline::CullGroups, SortGroups and SortVisibleHeads, on emu.py's pipelines, in place (arena.h).
#include "port/tests/arena.h"

#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxDraw.h"

using namespace arena;

namespace {
constexpr uint64_t kDefaultBone = 0x803a1360, kDefaultCast = 0x805132f0;
uint32_t g_tls;
gsys::RenderPipelineManager* g_manager;
struct Listener : gsys::ModelGroupListener {
    void OnVisible(gsys::ModelGroup& g, gsys::ModelUnit& m, uint32_t head, uint32_t order) override {
        next(10, {u(this), u(&g), u(&m), head, order});
    }
};
struct Callback : gsys::ModelCullCallback {
    void OnCull(float scale, gsys::ModelUnit& m, uint32_t mask) override { next(11, {u(this), u(&m), mask, fb(scale)}); }
};
uint64_t slot(const void* p, uint64_t offset) { return at<uint64_t>(at<uint64_t>(u(p)) + offset); }

// This program's tables in for the group's listener and its nodes' callbacks
void tables(uint64_t group) {
    static const Listener listener;
    static const Callback callback;
    const auto& g = at<gsys::ModelGroup>(group);
    if (g.pListener) put_vtable(u(g.pListener), &listener);
    for (uint32_t i = 0; i < g.nodeCount; i++) {
        for (gsys::ModelCullCallback* p : g.pNodes[i].callbacks) put_vtable(u(p), &callback);
    }
}
void pipeline(uint64_t p) {
    for (uint64_t o : {0x3240, 0x3250, 0x3260})
        for (int32_t i = 0; i < at<int32_t>(p + o); i++) tables(at<uint64_t>(at<uint64_t>(p + o + 8) + 8 * uint64_t(i)));
}
}  // namespace

namespace nn::os {
void YieldThread() {}
s32 GetCurrentCoreNumber() { return 5; }
u64 GetTlsValue(TlsSlot) { return g_tls; }
}  // namespace nn::os

namespace gsys {
nn::util::MatrixRowMajor4x3f GetUnitBoneMatrix(const ModelUnit& unit, s32 bone) {
    if (slot(&unit, 0x78) == kDefaultBone) return CalcUnitBoneMatrix(unit, bone);
    next(3, {u(&unit), static_cast<uint32_t>(bone)});
    return at<nn::util::MatrixRowMajor4x3f>(u(&unit) + 0x118);
}
ModelUnit* CastModelUnit(ModelUnit* p) {
    return slot(p, 0) == kDefaultCast || !(at<uint32_t>(u(p) + 0x18) & 1) ? p : nullptr;
}
void ApplyGroupAnimation(ModelGroup& group) { next(8, {u(&group)}); }
void UpdateGroupListener(ModelGroup& group, ModelGroupListener* p) { next(13, {u(&group), u(p)}); }
void PrepareUnitPoints(ModelUnit& unit) { next(14, {u(&unit)}); }
void CullModel(ModelUnit& unit, u16 flags, ModelView* pSets, u8 count, const RenderPipeline& p, s32 core) {
    next(9, {u(&unit), flags, u(pSets), count, u(&p), static_cast<uint32_t>(core)});
}
VfxManager* GetPipelineVfxManager() {
    static VfxManager manager;
    return &manager;
}
void VfxManager::Calc() { next(6, {}); }
void DynamicResolution::Update(s32 count, RenderPipeline* const* pp) {
    next(7, {u(this), static_cast<uint32_t>(count), u(pp)});
}
void RenderPipeline::RunFrameJobs(f32 step, RenderViewUpdateArg& arg) {
    next(1, {u(this), fb(step), arg.coreIndex});
    arg.unk08 = static_cast<u8>(g_manager->reserved21c[0] >> (this != g_manager->ppPipelines[0]) & 1);
}
void RenderPipeline::BeginFrame() { next(4, {u(this)}); }
void RenderPipeline::UpdateViewBiases() { next(5, {u(this)}); }
void RenderPipeline::BeginView(s32) { fail("a view"); }
void RenderPipelineManager::WaitForCalc() {
    next(2, {});
    const uint32_t all = ~(~0u << g_manager->pipelineCount);
    g_manager->biasStarted = g_manager->groupSortStarted = g_manager->groupSortDone = g_manager->visibleHeadsDone = all;
}
u32 GetFrameCounter() { return 0; }
u32 GetViewFrameCounter() { return 0; }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 0) {
            g_manager = &at<gsys::RenderPipelineManager>(k.a[0]);
            g_tls = static_cast<uint32_t>(k.a[1]);
            for (int32_t i = 0; i < g_manager->pipelineCount; i++) pipeline(u(g_manager->ppPipelines[i]));
            g_manager->RunCalcJobs(bf(k.a[2]), {});
        } else if (k.kind == 1) {
            tables(k.a[0]);
            if (at<gsys::ModelGroup>(k.a[0]).UpdateFrame() != (k.result & 1)) fail("the result");
        } else {
            auto& p = at<gsys::RenderPipeline>(k.a[0] - 0x31f8);
            pipeline(u(&p));
            if (k.kind == 2) p.CullGroups(at<gsys::RenderViewUpdateArg>(k.a[1]));
            else if (k.kind == 3) p.SortGroups();
            else p.SortVisibleHeads();
        }
    });
}
