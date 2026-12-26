// What the operating system, the settings and the renderer give (engine_System.h), in the game: the tests have their own
#include "engine/engine_System.h"

#include "engine/engine_Waits.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_WorldEnv.h"
#include "guest/hos_guest.h"
#include "hos.h"
#include "image_symbols.h"
#include "nn/os/os_Thread.h"
#include "ounce/ounce_Diagnostics.h"
#include "ounce/ounce_FrameWhole.h"
#include "ounce/ounce_Hud.h"
#include "ounce/ounce_NvnProcs.h"
#include "ounce/ounce_Passes.h"
#include "ounce/ounce_Picture.h"
#include "ounce/ounce_RenderScale.h"
#include "ounce/ounce_ShadowResolution.h"
#include "ounce/ounce_TransientPool.h"
#include "ounce/ounce_WorldFreeze.h"

namespace engine {

namespace {

/// DEVIATION(world-freeze): the stars twinkle by a clock of their own, which takes the frame timer's step
void HoldStars() {
    if (gsys::s_pEnvPlayer == nullptr || gsys::s_pEnvPlayer->pScene == nullptr) return;
    if (gsys::EnvStars* pStars = gsys::s_pEnvPlayer->pScene->pStars) pStars->phase = 0.0f;
}

}  // namespace

f32 FixedRenderScale() { return ounce::GetFixedRenderScale(); }
void DynamicResolutionRan() { ounce::CountDynamicResolution(); }
u64 PictureSize() { return ounce::GetFrameSize().GetWord(); }
u64 BootPictureSize() { return ounce::GetBootPictureSize().GetWord(); }
bool TakeDisplayRefresh() {
    const bool isResized = ounce::TakeFrameResize();
    if (isResized) ounce::GetHud().Reshape();
    ounce::GetHud().Follow();
    return isResized;
}
u64 WindowFrameSize() { return ounce::GetWindowFrameSize().GetWord(); }
f32 SunShadowScale() { return ounce::GetSunShadowScale(); }
f32 LocalShadowScale() { return ounce::GetLocalShadowScale(); }
f32 GlobalStep(f32 base, f32 quotient) {
    ounce::WorldFreeze& freeze = ounce::GetWorldFreeze();
    freeze.StartFrame();
    if (freeze.HoldsClocks()) HoldStars();
    return freeze.Step(base, quotient);
}
u32 WorkerIndex() {
    // (the engine's worker threads keep their number, from 1 on; for any other it is the core)
    const u64 worker = nn::os::GetTlsValue(nn::os::TlsSlot{g_worker_tls_slot});
    return worker != 0 ? static_cast<u32>(worker - 1) : static_cast<u32>(hos_current_core(0));
}
void* ThreadValue(u32 slot) { return reinterpret_cast<void*>(nn::os::GetTlsValue(nn::os::TlsSlot{slot})); }
u32 WholeFrames(const void* pCounter, f32 frames) { return ounce::WholeFrames(pCounter, frames); }
void AdjustViewport(s32* pX, s32* pY, u32* pWidth, u32* pHeight) { ounce::FitSavePicture(ounce::GetFrameShape().ratio, pX, pY, pWidth, pHeight); }
u64 TransientRangeSize(u64 poolSize) { return ounce::TransientRangeSize(poolSize); }
void TransientPool(u64 begin, u64 end) { ounce::TransientPool(begin, end); }
u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment) {
    return ounce::TransientImageNeed(target, format, samples, width, height, depth, levels, pAlignment);
}
void TransientSlot(u64 address, u64 size) { ounce::TransientSlot(address, size); }
void TransientOutside(const char* pName, u32 width, u32 height, u64 size) { ounce::TransientOutside(pName, width, height, size); }
void TargetGiven(const vk::Texture& texture, u64 address) { ounce::TargetGiven(texture, address); }
void CountVfx(VfxCount count, s64 amount, const char* pEffect) { ounce::CountVfx(static_cast<s32>(count), amount, pEffect); }
void DeviationRan(const char* pId) { ounce::DeviationRan(pId); }
bool KnowsPass(const gsys::RenderPassKey& key) { return ounce::KnowsPass(key); }
void InlinePassNote(const void* pKey, void* pHolder, u32 isViewPass) { ounce::InlinePassNote(pKey, pHolder, isViewPass); }
GuestCode GetNvnProc(const char* pName) { return static_cast<GuestCode>(reinterpret_cast<uintptr_t>(ounce::GetNvnProc(pName))); }
void Fatal(const char* pMessage) { hos_fatal(nullptr, "%s", pMessage); }

void WaitForChange(nn::os::AtomicRef<u64> value, u64& place, u64 seen) {
    const u64 monitor = AtomicMonitor(&place);
    if (value.load(nn::os::MemoryOrder_Acquire) == seen) AtomicWait(&place, monitor);
}

void WakeWaiters(nn::os::AtomicRef<u64>, u64& place) { AtomicNotifyAll(&place); }

}  // namespace engine
