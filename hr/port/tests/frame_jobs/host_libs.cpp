// The libs side of the frame's jobs, the views' biases and the effects' calc: gsys::RenderPipeline::RunFrameJobs and
// UpdateViewBiases, gsys::VfxManager::Calc (arena.h).
#include "port/tests/arena.h"

#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/os/os_Tick.h"

using namespace arena;

namespace {

s64 g_tick;

struct Listener final : gsys::RenderPipelineListener {
    void OnViewEvent(u32 event, gsys::RenderPipeline& p, gsys::RmViewRecord& view) override { next(22, {u(this), event, u(&p), u(&view)}); }
    void OnFrameEvent(u32 event, gsys::RenderPipeline& p) override { next(23, {u(this), event, u(&p)}); }
    void OnFrameJob(u32 stage, gsys::RenderPipeline& p, s32 index) override { next(21, {u(this), stage, u(&p), static_cast<uint32_t>(index)}); }
    void OnItemsChanged(gsys::RenderPipeline& p) override { next(24, {u(this), u(&p)}); }
};
struct Item final : gsys::ViewWorkItem {
    void OnItemsChanged(gsys::RenderPipeline& p) override { next(25, {u(this), u(&p)}); }
};

}  // namespace

namespace nn::os {
void YieldThread() { next(1, {}); }
void LockMutex(MutexType* p) { next(5, {u(p)}); }
void UnlockMutex(MutexType* p) { next(6, {u(p)}); }
Tick GetSystemTick() { return next(12, {}), g_tick += 0x123; }
}  // namespace nn::os

namespace gsys {
VfxManager* GetPipelineVfxManager() { return at<VfxManager*>(kData + 8); }
void UpdateObject32f8(void* p) { next(2, {u(p)}); }
void UpdateObject3b68(PipelineObject3b68& o) { next(3, {u(&o)}); }
void PipelineEffects::UpdateGroups() { next(4, {u(this)}); }
void PipelineEffects::Calc() { next(9, {u(this)}); }
void CalcVfxGroup(nn::vfx::System& system, s32 group, s32 pass) { next(10, {u(&system), static_cast<uint32_t>(group), static_cast<uint32_t>(pass)}); }
void VfxManager::PrepareCalc() { next(11, {u(this)}); }
void ViewWorkEnd::BeginView(RmViewRecord& view) { next(7, {u(this), u(&view)}); }
void SetCameraView(RmViewRecord& v, u32 index, const nn::util::MatrixRowMajor4x3f& view, sead::Projection& projection,
                   const nn::util::MatrixRowMajor4x3f& cullView, const u64*) {
    next(8, {u(&v), index, u(&view), u(&projection), u(&cullView)});
}
const u64* GetCameraViewUserData() { return nullptr; }
void RenderPipeline::SetOption1c8(u32 index, bool isOn) { next(20, {u(this), index, isOn}); }
void RenderPipelineListener::NotifyViewJob(u32, RenderPipeline&, RmViewRecord&, u32) {}
void RenderPipelineListener::NotifyFrameJob(u32, RenderPipeline&, s32) {}
}  // namespace gsys

int main(int argc, char** argv) {
    static const Listener listener;
    static const Item item;
    return run(argc, argv, [](const Case& k) {
        g_tick = 0;
        if (k.kind == 2) return at<gsys::VfxManager>(k.a[0]).Calc();
        auto& p = at<gsys::RenderPipeline>(k.a[0]);
        if (p.pListener != nullptr) put_vtable(u(p.pListener), &listener);
        for (s32 i = 0; i < p.workItemCount; ++i) put_vtable(u(p.ppWorkItems[i]), &item);
        if (k.kind == 0) p.RunFrameJobs(bf(k.a[2]), at<gsys::RenderViewUpdateArg>(k.a[1]));
        else p.UpdateViewBiases();
    });
}
