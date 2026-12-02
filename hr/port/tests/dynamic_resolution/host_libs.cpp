// The libs side of the dynamic resolution's update: gsys::DynamicResolution::Update (arena.h).
#include "port/tests/arena.h"

#include "gsys/gsys_DynamicResolution.h"

using namespace arena;

namespace {

struct Action final : gsys::GpuTimeAction {
    void Update() override { next(1, {u(this)}); }
    void Begin(s32 index, gsys::RenderPipeline& p, bool isOn) override { next(2, {u(this), static_cast<uint32_t>(index), u(&p), isOn}); }
    void Apply(s32 index, gsys::RenderPipeline& p) override { next(3, {u(this), static_cast<uint32_t>(index), u(&p)}); }
    void Reset(s32 index, gsys::RenderPipeline& p) override { next(4, {u(this), static_cast<uint32_t>(index), u(&p)}); }
};

struct Pipelines {
    s32 count;
    u32 reserved;
    gsys::RenderPipeline* const* pp;
};

}  // namespace

namespace gsys {
GpuTimes& GetGpuTimes() { return *at<GpuTimes*>(kData + 8); }
}  // namespace gsys

int main(int argc, char** argv) {
    static const Action action;
    return run(argc, argv, [](const Case& k) {
        auto& d = at<gsys::DynamicResolution>(k.a[0]);
        for (s32 i = 0; i < d.frameCount; ++i) {
            put_vtable(u(&d.pFrames[i].resolution), &action);
            put_vtable(u(&d.pFrames[i].valueAction), &action);
            put_vtable(u(&d.pFrames[i].featureAction), &action);
        }
        const auto& pipelines = at<Pipelines>(k.a[1]);
        d.Update(pipelines.count, pipelines.pp);
    });
}
