// Compares gsys::RunSceneFrameJob and the small steps it calls (libs/src/gsys/gsys_SceneFrameJobs.cpp) with the engine's
// 0x831f25a0, 0x831f6180, 0x831f9f40, 0x80353460, 0x80353670 and the parameter getters 0x803533a0, 0x80353400 from emu.py,
// in place. Every word is compared exactly: each float is one rounded operation, or a copy.
// The larger parts the jobs call are stand-ins, logged. Not ported: 0x8034f440 (dead), 0x831f7cf0 (makes a text and drops it) and, in
// 0x80353670, the flag that lists a box of the function's own stack; the cases keep it off.
// Coverage 643 / 657 (the rest is that flag). Planted bugs 279 / 282; the others change nothing: `1u << 0` as `1u >> 0`,
// `height >= 900` (900 gives 1 either way), the last job's break.
// Build and run: LIBS=1 hr/port/tests/run.sh scene_frame_jobs [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_Water.h"
#include "gsys/gsys_WhiteBalance.h"

using namespace arena;

enum Tag : uint32_t { T_LOCK = 1, T_UNLOCK, T_BE8, T_ACTORS, T_WATER, T_FREE, T_PROBE, T_UNIT, T_DOF, T_FIND, T_SET, T_WHITE, T_BEGIN, T_SSAO, T_LIGHTS, T_SHADING, T_VISIBILITY, T_CAST };

static const gsys::SystemTextureSet* g_system;
static gsys::RenderPipeline* g_pipeline;

namespace nn::os {
void LockMutex(MutexType* p) { next(T_LOCK, {u(p)}); }
void UnlockMutex(MutexType* p) { next(T_UNLOCK, {u(p)}); }
}  // namespace nn::os
namespace agl::utl {
const void* CastParameterObject(const void* p, const ParameterTypeId&) { return next(T_CAST, {u(p)})[1] ? p : nullptr; }
}  // namespace agl::utl
namespace agl::env {
void CubeUnitPoolMutex::Lock() { next(T_LOCK, {u(this)}); }
void CubeUnitPoolMutex::Unlock() { next(T_UNLOCK, {u(this)}); }
}  // namespace agl::env
extern "C" {
void __wrap__ZN3agl3env13CubeProbeCopy6UpdateERA3_Kf(agl::env::CubeProbeCopy* p, const float (&v)[3]) { next(T_PROBE, {u(p), fb(v[0]), fb(v[1]), fb(v[2])}); }
bool __wrap__ZN3agl3env13CubeProbeCopy18UpdateUnitPositionEv(agl::env::CubeProbeCopy* p) { next(T_UNIT, {u(p)}); return false; }
}
namespace gsys {
const agl::utl::ParameterTypeId EnvParamTypeId{&EnvParamTypeId};
const SystemTextureSet& GetSystemTextures() { return *g_system; }
void RmMutex::Lock() { next(T_LOCK, {u(this)}); }
void RmMutex::Unlock() { next(T_UNLOCK, {u(this)}); }
void EnvBe8::Update(WaterVolumeObject&, EnvBa0&, const SceneActorGlobals&) { ::next(T_BE8, {u(this)}); }
void EnvBa0::UpdateFrame(const EnvBe8&, s32, const SceneActorGlobals&) { ::next(T_ACTORS, {u(this)}); }
void WaterVolumeObject::UpdateFrame(f32, const EnvBe8&, RmShadowBoxList&, const SceneModelManager&, PhysicsWorld&) { next(T_WATER, {u(this), u(g_pipeline)}); }
void RmShadowBoxList::FreeBox(RmShadowBox& box) { next(T_FREE, {u(&mutex), u(&box)}); }
void DofSettings::Update(VfxGsysState&) { next(T_DOF, {u(this)}); }
s32 RmParamSet::FindParam(s32 context, const char* pName) const {
    if (std::strcmp(pName, "p_dynamic_resolution_ratio") != 0) fail("name");
    return static_cast<s32>(next(T_FIND, {u(this), static_cast<u32>(context)})[2]);
}
void RmParamSet::SetParam(s32 context, s32 index, f32 value) { next(T_SET, {u(this), static_cast<u32>(context), static_cast<u32>(index), fb(value)}); }
void EnvWhiteBalance::Update() { next(T_WHITE, {u(this)}); }
void LocalShadowManager::BeginFrame(RenderPipeline& p, const EnvLightState* pSun) { next(T_BEGIN, {u(this), u(&p), u(pSun)}); }
void LocalShadowManager::ReadLightVisibility() { next(T_VISIBILITY, {u(this)}); }
void Ssao::UpdateBlur() { next(T_SSAO, {u(this)}); }
void EnvBa0::WriteLights(u32 view, LocalShadowManager& s) { next(T_LIGHTS, {u(this), view, u(&s)}); }
void SceneShadingAnalyzer::Update(u32 flags, const EnvPlayer&) { next(T_SHADING, {u(this), flags, fb(unk37c)}); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        gsys::SceneJobGlobals globals;
        globals.pGraphics = &at<gsys::RmGraphicsState>(k.a[2]);
        globals.pFrameTimer = &at<gsys::FrameTimer>(k.a[3]);
        globals.pIsLastOfEight = &at<u8>(k.a[4]);
        g_system = &at<gsys::SystemTextureSet>(k.a[5]);
        // (only passed on, with its scene)
        static gsys::RmScene scene;
        static gsys::EnvPlayer player;
        player.pScene = &scene;
        globals.pPlayer = &player;
        g_pipeline = at<gsys::FrameJobEvent>(k.a[1]).pPipeline;
        globals.pVfxGsys = &at<gsys::VfxGsysState>(kData);       // (the same)
        if (gsys::RunSceneFrameJob(at<gsys::RmScene>(k.a[0]), at<gsys::FrameJobEvent>(k.a[1]), globals) != (k.result == 1)) fail("result");
    });
}
