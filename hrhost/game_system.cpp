// The operating system, the settings and the renderer, as the host program gives them (engine_System.h)
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "engine/engine_Waits.h"
#include "game_call.h"

namespace engine {

f32 FixedRenderScale() { return CALL_HOST(fixed_render_scale); }
void DynamicResolutionRan() { CALL_HOST(dynamic_resolution_ran); }
u64 PictureSize() { return CALL_HOST(picture_size); }
u32 DisplayRefreshWanted(void* pSettings) { return CALL_HOST(display_refresh_wanted, pSettings); }
u64 WindowFrameSize() { return CALL_HOST(window_frame_size); }
f32 SunShadowScale() { return CALL_HOST(sun_shadow_scale); }
u32 IsChecking() { return CALL_HOST(is_checking); }
void LockMutex(void* pMutex) { CALL_HOST(lock_mutex, pMutex); }
void UnlockMutex(void* pMutex) { CALL_HOST(unlock_mutex, pMutex); }
u32 TryLockMutex(void* pMutex) { return CALL_HOST(try_lock_mutex, pMutex); }
void InitializeMutex(void* pMutex, u32 recursive, s32 lockLevel) { CALL_HOST(initialize_mutex, pMutex, recursive, lockLevel); }
void FinalizeMutex(void* pMutex) { CALL_HOST(finalize_mutex, pMutex); }
void WaitEvent(void* pEvent) { CALL_HOST(wait_event, pEvent); }
void SignalEvent(void* pEvent) { CALL_HOST(signal_event, pEvent); }
void WaitSystemEvent(void* pEvent) { CALL_HOST(wait_system_event, pEvent); }
void YieldThread() { CALL_HOST(yield_thread); }
u64 AtomicMonitor(const void* pValue) { return CALL_HOST(atomic_monitor, pValue); }
void AtomicWait(const void* pValue, u64 monitor) { CALL_HOST(atomic_wait, pValue, monitor); }
void AtomicNotifyAll(const void* pValue) { CALL_HOST(atomic_notify_all, pValue); }
u32 WorkerIndex() { return CALL_HOST(worker_index); }
u64 SystemTick() { return CALL_HOST(system_tick); }
void*ThreadValue(u32 slot) { return CALL_HOST(thread_value, slot); }
u32 WholeFrames(const void* pCounter, f32 frames) { return CALL_HOST(whole_frames, pCounter, frames); }
void NameLayerList() { CALL_HOST(name_layer_list); }
void NameComputeList() { CALL_HOST(name_compute_list); }
void NameGateList() { CALL_HOST(name_gate_list); }
void NameHeadList() { CALL_HOST(name_head_list); }
void AdjustViewport(s32* pX, s32* pY, u32* pWidth, u32* pHeight) { CALL_HOST(adjust_viewport, pX, pY, pWidth, pHeight); }
u32 IsMutexHeld(void* pMutex) { return CALL_HOST(is_mutex_held, pMutex); }
u32 ParkFrames() { return CALL_HOST(park_frames); }
u32 ParkFill() { return CALL_HOST(park_fill); }
u64 TransientRangeSize(u64 poolSize) { return CALL_HOST(transient_range_size, poolSize); }
u64 VirtualPoolRange(const void* pNvnPool, u64* pSize) { return CALL_HOST(virtual_pool_range, pNvnPool, pSize); }
u32 TransientPool(u64 begin, u64 end) { return CALL_HOST(transient_pool, begin, end); }
u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment) { return CALL_HOST(transient_image_need, target, format, samples, width, height, depth, levels, pAlignment); }
void TransientSlot(u64 address, u64 size) { CALL_HOST(transient_slot, address, size); }
void TransientOutside(const char* pName, u32 width, u32 height, u64 size) { CALL_HOST(transient_outside, pName, width, height, size); }
void TargetGiven(const void* pNvnTexture, u64 address) { CALL_HOST(target_given, pNvnTexture, address); }
void*DtaAllocAt(u32 place, void* pAllocator, void* pHolder, const void* pDesc, u32 flags) { return CALL_HOST(dta_alloc_at, place, pAllocator, pHolder, pDesc, flags); }
u32 LocalShadowRounding() { return CALL_HOST(local_shadow_rounding); }
f32 LocalShadowScale() { return CALL_HOST(local_shadow_scale); }
void CountStep(s32 step) { CALL_HOST(count_step, step); }
void CheckShape(const char* pName) { CALL_HOST(check_shape, pName); }
void NameJobList(const void* pKeyRecord) { CALL_HOST(name_job_list, pKeyRecord); }
void InlinePassNote(const void* pKey, void* pHolder, u32 isViewPass) { CALL_HOST(inline_pass_note, pKey, pHolder, isViewPass); }
u32 IsCheckRepeat() { return hr_host_is_check_repeat(); }
u32 TakeKeptAnswer(const void* pCode, const void* pObject, u64* pAnswer) { return hr_host_take_kept_answer(pCode, pObject, pAnswer); }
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
