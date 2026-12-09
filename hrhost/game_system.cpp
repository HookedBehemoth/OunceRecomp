// The operating system, the settings and the renderer, as the host program gives them (engine_System.h)
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "engine/engine_Waits.h"
#include "game_call.h"
#include "nn/os/os_Thread.h"
#include "ounce/ounce_Diagnostics.h"
#include "ounce/ounce_FrameWhole.h"
#include "ounce/ounce_Passes.h"
#include "ounce/ounce_RenderLists.h"
#include "ounce/ounce_TexturePlaces.h"
#include "ounce/ounce_TransientPool.h"

namespace engine {

f32 FixedRenderScale() { return CALL_HOST(fixed_render_scale); }
void DynamicResolutionRan() { CALL_HOST(dynamic_resolution_ran); }
u64 PictureSize() { return CALL_HOST(picture_size); }
u32 DisplayRefreshWanted(void* pSettings) { return CALL_HOST(display_refresh_wanted, pSettings); }
u64 WindowFrameSize() { return CALL_HOST(window_frame_size); }
f32 SunShadowScale() { return CALL_HOST(sun_shadow_scale); }
u64 AtomicMonitor(const void* pValue) { return CALL_HOST(atomic_monitor, pValue); }
void AtomicWait(const void* pValue, u64 monitor) { CALL_HOST(atomic_wait, pValue, monitor); }
void AtomicNotifyAll(const void* pValue) { CALL_HOST(atomic_notify_all, pValue); }
u32 WorkerIndex() { return CALL_HOST(worker_index); }
void*ThreadValue(u32 slot) { return reinterpret_cast<void*>(nn::os::GetTlsValue(nn::os::TlsSlot{slot})); }
u32 WholeFrames(const void* pCounter, f32 frames) { return ounce::WholeFrames(pCounter, frames); }
void NameLayerList() { ounce::NameLayerList(); }
void NameComputeList() { ounce::NameComputeList(); }
void NameGateList() { ounce::NameGateList(); }
void NameHeadList() { ounce::NameHeadList(); }
void AdjustViewport(s32* pX, s32* pY, u32* pWidth, u32* pHeight) { CALL_HOST(adjust_viewport, pX, pY, pWidth, pHeight); }
u32 ParkFrames() { return CALL_HOST(park_frames); }
u32 ParkFill() { return CALL_HOST(park_fill); }
u64 TransientRangeSize(u64 poolSize) { return ounce::TransientRangeSize(poolSize); }
u64 VirtualPoolRange(const void* pNvnPool, u64* pSize) { return ounce::VirtualPoolRange(pNvnPool, pSize); }
u32 TransientPool(u64 begin, u64 end) { return ounce::TransientPool(begin, end); }
u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment) {
    return ounce::TransientImageNeed(target, format, samples, width, height, depth, levels, pAlignment);
}
void TransientSlot(u64 address, u64 size) { ounce::TransientSlot(address, size); }
void TransientOutside(const char* pName, u32 width, u32 height, u64 size) { ounce::TransientOutside(pName, width, height, size); }
void TargetGiven(const void* pNvnTexture, u64 address) { ounce::TargetGiven(pNvnTexture, address); }
void*DtaAllocAt(u32 place, void* pAllocator, void* pHolder, const void* pDesc, u32 flags) {
    return ounce::DtaAllocAt(place, pAllocator, pHolder, pDesc, flags);
}
u32 LocalShadowRounding() { return CALL_HOST(local_shadow_rounding); }
f32 LocalShadowScale() { return CALL_HOST(local_shadow_scale); }
void CountStep(s32 step) { ounce::CountStep(step); }
void CountVfx(VfxCount count, s64 amount, const char* pEffect) { ounce::CountVfx(static_cast<s32>(count), amount, pEffect); }
void DeviationRan(const char* pId) { ounce::DeviationRan(pId); }
void NameJobList(const void* pKeyRecord) { ounce::NameJobList(pKeyRecord); }
void InlinePassNote(const void* pKey, void* pHolder, u32 isViewPass) { ounce::InlinePassNote(pKey, pHolder, isViewPass); }
void Fatal(const char* pMessage) { CALL_HOST(fatal, pMessage); }

void WaitForChange(std::atomic_ref<u64> value, u64& place, u64 seen) {
    const u64 monitor = AtomicMonitor(&place);
    if (value.load(std::memory_order_acquire) == seen) AtomicWait(&place, monitor);
}

void WakeWaiters(std::atomic_ref<u64>, u64& place) { AtomicNotifyAll(&place); }

CodeResult RunCode(const char* pName, const void* pCode, const CodeRegisters& registers) {
    const auto code = reinterpret_cast<uint64_t>(pCode);
    hrhost::CountCall(hrhost::CallKind::Virtual, pName, code);
    HosGuestArgs args = {};
    std::memcpy(args.x, registers.wholes, sizeof registers.wholes);
    for (u32 i = 0; i < registers.fractionCount; ++i) std::memcpy(args.v[i], &registers.fractions[i], sizeof registers.fractions[i]);
    args.xs = (1u << registers.wholeCount) - 1;
    args.vs = (1u << registers.fractionCount) - 1;
    HosGuestRet ret;
    hos_guest_fn(pName, 0, 0, code, &args, &ret);
    CodeResult result;
    result.whole = ret.x0;
    std::memcpy(&result.fraction, ret.v[0], sizeof result.fraction);
    return result;
}

}  // namespace engine
