// Compares gsys::RunSceneViewJob and EnvC20::WriteValues (libs/src/gsys/gsys_SceneViewJobs.cpp) with the engine's
// 0x80ad5850 and 0x80353560 from emu.py, in place. The parts the jobs call are stand-ins: their calls and arguments are
// logged and compared, the same in both. Integers, flags and addresses are compared exactly.
// Floats: the reciprocals and scales are one division (exact). The depth of field's angle is b + f (fovy - b), which the
// engine rounds once and the compiler may round twice: for the fovy >= 0.1 and f <= 4 used here the product is at most 7,
// the sum can cancel to near 0, so the bound is absolute: 2 * 7 * 2^-24 < 1e-6.
// Coverage 400 / 400. Planted bugs 238 / 242; the others change nothing: the last light job + 1 (that job has its own
// case), `value <= target` (an equal value is set to the target again), two breaks with nothing behind them for the job.
// Build and run: LIBS=1 hr/port/tests/run.sh scene_view_jobs [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_ScreenSpaceShadow.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_Water.h"

using namespace arena;

enum Tag : uint32_t { T_REQUEST = 1, T_AF8, T_SUN, T_DOF, T_SLOTS, T_WATER, T_ITEM, T_SHADOW, T_GPU, T_SSAO, T_CASTERS, T_LIGHTS };

namespace agl { u32 GetGraphicsDepthMode() { return 0; } }

namespace gsys {
void ViewRequestSet::UpdateView(const nn::util::MatrixRowMajor4x3f& v, const nn::util::MatrixRowMajor4x4f& p, u32 i) { next(T_REQUEST, {u(this), u(&v), u(&p), i}); }
void EnvAf8::UpdateView(u32 i, const sead::Frustum& f) { next(T_AF8, {u(this), i, u(&f)}); }
void SunOcclusion::UpdateView(u32 i, const sead::Frustum& f, const nn::util::Float3& d) { next(T_SUN, {u(this), i, u(&f), u(&d)}); }
void DofSettings::UpdateView(u32 i, f32 fovy) {
    const uint64_t* w = next(T_DOF, {u(this), i});
    const float engine = std::bit_cast<float>(static_cast<uint32_t>(w[2]));
    if (!(std::abs(engine - fovy) < 1e-6f)) fail("fovy");
}
const SystemTextureSet& GetSystemTextures() { static const SystemTextureSet none; return none; }
void WriteViewSystemSlotsEnv(const SlotSource& s, const RmScene& scene, const agl::env::CubeManager* p, RmViewRecord& v, const EnvWaterSurface& w, const SystemTextureSet&) {
    next(T_SLOTS, {u(&s), u(&scene), u(p), u(&v), u(&w)});
}
void BuildWaterVolumeViewList(WaterVolumeObject& o, u32 i, const sead::Frustum& f) { next(T_WATER, {u(&o), i, u(&f)}); }
void EnvItemCamera::Update(u32 copy, const nn::util::MatrixRowMajor4x3f& v, const nn::util::MatrixRowMajor4x4f& p) { next(T_ITEM, {u(this), copy, u(&v), u(&p)}); }
void ScreenSpaceShadow::UpdateView(const nn::util::Float3& d, const sead::Frustum& f) { next(T_SHADOW, {u(this), u(&d), u(&f)}); }
void GpuCullCamera::Update(const sead::Frustum& f, u32) { next(T_GPU, {u(this), u(&f)}); }
void Ssao::UpdateView(const sead::Frustum& f, u32 i) { next(T_SSAO, {u(this), u(&f), i}); }
void LocalShadowManager::UpdateCasterView(RmViewRecord& v, bool first, const nn::util::Float3&) {
    const uint64_t* w = next(T_CASTERS, {u(this), u(&v)});
    if (first != (w[2] == 0)) fail("first view");
}
void LocalShadowManager::UpdateLightViews(s32 first, s32 step) { next(T_LIGHTS, {u(this), static_cast<u32>(first), static_cast<u32>(step)}); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& scene = at<gsys::RmScene>(k.a[0]);
        if (gsys::RunSceneViewJob(scene, at<gsys::ViewJobEvent>(k.a[1])) != (k.result == 1)) fail("result");
    });
}
