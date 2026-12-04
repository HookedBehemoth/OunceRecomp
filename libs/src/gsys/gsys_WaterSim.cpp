#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SurfaceVfx.h"
#include "gsys/gsys_Water.h"
#include "nvn/nvn_Procs.h"

#include <algorithm>
#include <iterator>

namespace gsys {

namespace {

constexpr s32 kGroups = 32;   // each dispatch's, both ways
constexpr s32 kTexture_Scene = 26;   // the view's system texture the simulation reads

enum ImageSlot : u32 { Image_ReadHeight = 0, Image_ReadVelocity = 1, Image_WriteHeight = 2, Image_WriteVelocity = 3 };

template <typename T>
const T* Load(const void* pAddress) {
    return *static_cast<const T* const*>(pAddress);
}

const agl::RegisteredTextureData& AsTexture(const ShadowViewSource& source) {
    return reinterpret_cast<const agl::RegisteredTextureData&>(source);
}
agl::TextureSamplerData& AsSampler(u8* pSampler) { return *reinterpret_cast<agl::TextureSamplerData*>(pSampler); }

/// The calling thread's record of the frame's time; null: it reads the timer's own (as GetCoreRecord)
const FrameTimer::CoreRecord* GetThreadRecord(const FrameTimer& timer) {
    if (timer.usesCoreRecords == 0) return nullptr;
    const engine::Addresses& addresses = engine::GetAddresses();
    const auto& system = *Load<ThreadSystem>(addresses.pThreadSystem);
    if (system.pJobThreads == nullptr) return nullptr;
    const u32 slot = *reinterpret_cast<const u32*>(&Load<ThreadRegistry>(addresses.pThreadRegistry)->threadSlot);
    const auto* pThread = static_cast<const ThreadObject*>(engine::ThreadValue(slot));
    if (pThread == nullptr || pThread->kind != ThreadObject::Kind_Unk10) return nullptr;
    const JobThreadIds& jobs = *system.pJobThreads;
    const bool isJob = std::find(std::begin(jobs.coreThreadIds), std::end(jobs.coreThreadIds), pThread->id) != std::end(jobs.coreThreadIds);
    if (pThread->id != system.mainThreadId && !isJob && pThread->id != jobs.extraThreadId) return nullptr;
    const u32 core = engine::WorkerIndex();
    return &timer.cores[core < FrameTimer::CoreCount ? core : 0];
}

/// The parameters of the first of the chain that has its own number of steps
s32 GetSubStep(const WaterSurfaceParam& first) {
    constexpr usize kVtableHeader = 0x10;
    const engine::Addresses& addresses = engine::GetAddresses();
    const WaterSurfaceParam* pParam = &first;
    while ((pParam->ownSubStep & 1) == 0 && pParam->hasParent != 0 && pParam->pParentLink != nullptr &&
           pParam->pParentLink->generation == pParam->linkGeneration && pParam->pParentLink->pObject != nullptr) {
        // (the class's type object is made at its first use; it is only its table of virtual functions)
        *static_cast<void**>(addresses.pWaterSurfaceType) = static_cast<u8*>(addresses.pSettingsTypeVtable) + kVtableHeader;
        void* pObject = const_cast<void*>(static_cast<const void*>(pParam->pParentLink->pObject));
        const void* pNext = engine::CallVirtual<void*>("settings_cast", 0, pObject, addresses.pWaterSurfaceType);
        if (pNext == nullptr) break;
        pParam = static_cast<const WaterSurfaceParam*>(pNext);
    }
    return pParam->subStep;
}

void BindImage(agl::DrawHolder& holder, const agl::ShaderProgram& program, agl::TextureImage& image, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::BindImage(holder, image, program.pSlots50[slot < program.slots50Count ? slot : 0u].location, 0);
}

void BindBlock(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void Dispatch(agl::DrawHolder& holder) { nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, kGroups, kGroups, 1); }

void WaitForWrite(agl::DrawHolder& holder, const agl::TextureImage& image) {
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(image), {1});
}

}  // namespace

void WaterSim::Simulate(agl::DrawHolder& holder, RmViewRecord& record) {
    constexpr u32 kVariation_Step = 1;
    constexpr u32 kVariation_FirstStep = 2;
    constexpr u32 kVariation_SecondSet = 2;   // added
    constexpr u32 kVariation_Result = 5;
    View& view = GetView(record.viewSlot);
    const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
    agl::TextureSampler& scene = *reinterpret_cast<agl::TextureSampler*>(reinterpret_cast<agl::SystemTextureTable&>(record).pSamplers[kTexture_Scene]);
    agl::record::Image writeHeight(AsTexture(view.height.GetOther()));
    agl::record::Image writeVelocity(AsTexture(view.velocity.GetOther()));
    agl::record::Image readHeight(AsTexture(view.height.GetCurrent()));
    agl::record::Image readVelocity(AsTexture(view.velocity.GetCurrent()));
    const auto show = [](agl::record::Image& image, const ShadowViewSource& source) {
        image.Get().Show(AsTexture(source), image.Get().level, image.Get().layer);
    };

    if ((flags & Flag_Clear) != 0) {
        const agl::ShaderProgram& program = *variations.pDefault;
        agl::record::BindProgram(holder, program);
        show(writeHeight, view.height.GetCurrent());
        BindImage(holder, program, writeHeight.Get(), Image_WriteHeight);
        show(writeVelocity, view.velocity.GetCurrent());
        BindImage(holder, program, writeVelocity.Get(), Image_WriteVelocity);
        Dispatch(holder);
        WaitForWrite(holder, writeHeight.Get());
        WaitForWrite(holder, writeVelocity.Get());
        flags &= ~Flag_Clear;
    }

    const auto& timer = *Load<FrameTimer>(engine::GetAddresses().pFrameTimer);
    const FrameTimer::CoreRecord* pTime = GetThreadRecord(timer);
    const s32 subStep = GetSubStep(*pSettings->pParam);
    const s32 steps = subStep * static_cast<s32>(engine::WholeFrames(this, pTime != nullptr ? pTime->step : timer.step));
    for (s32 i = 0; i < steps; i++) {
        u32 variation = i == 0 ? kVariation_FirstStep : kVariation_Step;
        if ((flags & Flag_SecondSet) != 0) variation += kVariation_SecondSet;
        const agl::ShaderProgram& program = *variations.GetVariation(variation);
        agl::record::BindProgram(holder, program);
        BindBlock(holder, program, view.block, 0);
        BindBlock(holder, program, blockA, 1);
        BindBlock(holder, program, blockB, 2);
        agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(view.heightSampler));
        agl::record::BindTexture(holder, program, 1, reinterpret_cast<agl::TextureSampler&>(view.velocitySampler));
        agl::record::BindTexture(holder, program, 2, scene);
        show(writeHeight, view.height.GetOther());
        BindImage(holder, program, writeHeight.Get(), Image_WriteHeight);
        show(writeVelocity, view.velocity.GetOther());
        BindImage(holder, program, writeVelocity.Get(), Image_WriteVelocity);
        show(readHeight, view.height.GetCurrent());
        BindImage(holder, program, readHeight.Get(), Image_ReadHeight);
        show(readVelocity, view.velocity.GetCurrent());
        BindImage(holder, program, readVelocity.Get(), Image_ReadVelocity);
        Dispatch(holder);
        WaitForWrite(holder, writeHeight.Get());
        WaitForWrite(holder, writeVelocity.Get());
        view.velocity.Flip();
        view.height.Flip();
        AsSampler(view.heightSampler).Show(AsTexture(view.height.GetCurrent()));
        AsSampler(view.velocitySampler).Show(AsTexture(view.velocity.GetCurrent()));
    }

    const agl::ShaderProgram& program = *variations.GetVariation(kVariation_Result);
    agl::record::BindProgram(holder, program);
    BindBlock(holder, program, view.block, 0);
    show(writeHeight, view.result);
    BindImage(holder, program, writeHeight.Get(), Image_WriteHeight);
    show(writeVelocity, view.velocity.GetCurrent());
    BindImage(holder, program, writeVelocity.Get(), Image_ReadVelocity);
    agl::record::BindTexture(holder, program, 2, scene);
    Dispatch(holder);
    WaitForWrite(holder, writeHeight.Get());
}

void WaterSim::Update(agl::DrawHolder& holder, RmViewRecord& view) {
    constexpr f32 kSecondsAfterChange = 3.0f;
    if (isOn != 1 || (flags & Flag_Pending) == 0) return;
    const bool isChanged = (flags & Flag_Changed) != 0;
    flags &= ~Flag_Pending;
    if (isChanged) {
        secondsLeft = kSecondsAfterChange;
    } else if (secondsLeft < 0.0f) {
        flags |= Flag_Clear;
        return;
    } else {
        const auto& timer = *Load<FrameTimer>(engine::GetAddresses().pFrameTimer);
        const FrameTimer::CoreRecord* pTime = GetThreadRecord(timer);
        secondsLeft -= pTime != nullptr ? pTime->unk08 : timer.unk08;
    }
    Simulate(holder, view);
}

}  // namespace gsys
