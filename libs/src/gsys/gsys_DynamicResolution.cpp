// The dynamic resolution: the GPU's time inside a budget, and how the GPU's time is measured
#include "gsys/gsys_DynamicResolution.h"

#include <new>

#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_BlockBind.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_Layer.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_BitUtil.h"

namespace agl {
__attribute__((weak)) extern const unsigned char s_RecordMemoryVirtuals[];   // (its GPU memory block's class)
}  // namespace agl

namespace gsys {

namespace {

constexpr f32 kResolutionStep = 0.01f;
constexpr f32 kLargestRatioMin = 0.999f;
constexpr f32 kTriedValue = 0.001f;
constexpr s32 kLastStep = 4;

constexpr f32 kMicrosPerNanosecond = 0.001f;
constexpr f32 kFrameMicros = 16666.666f;   // (a frame at 60 fps)

/// The stages the frame's default slots are bound in
constexpr nn::gfx::ProgramStage kSlotStages[] = {nn::gfx::ProgramStage::Vertex,  nn::gfx::ProgramStage::Fragment, nn::gfx::ProgramStage::Geometry,
                                                 nn::gfx::ProgramStage::Compute, nn::gfx::ProgramStage::Task,     nn::gfx::ProgramStage::Mesh};
constexpr s32 kSlotTextureCount = 32;
constexpr s32 kSlotBlockCount = 14;
constexpr u32 kBarrierBits = 0xff;
constexpr u32 kBarrierBitsAll = 0x1ff;

/// The graphics settings' flag the Perf item reads
constexpr u32 kTiledCacheInFrame = 1u << 0;   // the frame's 3D is drawn with the tiled cache on, at its tile size
constexpr u32 kTiledCacheEnable = 1;
constexpr u32 kTiledCacheDisable = 2;

/// Color reduction is a hint of NVN's the renderer does not have: the game's call of it stops the game too
void StopForColorReduction() {
    engine::Fatal("gsys: the Perf item turns color reduction on or off, which the renderer does not have");   // DEVIATION(color-reduction)
}

/// Binds the default sampler's texture at every texture slot of the stages (f_8074b560)
void BindSlotTextures(agl::RenderManager& manager, agl::DrawHolder& holder) {
    if (!NN_UTIL_HAS_ANY(manager.useFlags, agl::ManagerUseFlag::SlotTextures)) return;
    // (the system textures' +0x18, a sampler of the default texture)
    auto& sampler = *agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2D);
    for (s32 slot = 0; slot < kSlotTextureCount; slot++) {
        sampler.Refresh();
        if (!sampler.HasIds()) continue;
        const nn::gfx::DescriptorHandle handle = sampler.GetHandle();
        NvnCommandBufferObject* pCmd = holder.pCommands;
        nn::gfx::CommandBuffer cmd(pCmd);
        for (const nn::gfx::ProgramStage stage : kSlotStages) cmd.BindTexture(stage, slot, handle);
    }
}

/// Binds the render manager's slot block at every block slot of the stages (f_8074b820)
void BindSlotBlocks(agl::RenderManager& manager, agl::DrawHolder& holder) {
    if (!NN_UTIL_HAS_ANY(manager.useFlags, agl::ManagerUseFlag::SlotBlocks)) return;
    for (s32 slot = 0; slot < kSlotBlockCount; slot++) {
        const agl::UniformBlock& block = *manager.pSlotBlock;
        const u64 address = agl::GetBlockAddress(block, 0);
        const u32 size = block.GetSize();
        nn::gfx::CommandBuffer cmd(holder.pCommands);
        for (const nn::gfx::ProgramStage stage : kSlotStages) {
            if (block.HasUniformBind()) {
                cmd.BindUniformBuffer(stage, slot, address, size);
            } else if (static_cast<const agl::ShaderStorageBlock&>(block).HasStorageBind()) {
                cmd.BindStorageBuffer(stage, slot, address, size);
            } else {
                engine::Fatal("a block of an unknown class");   // DEVIATION(engine-classes-known-only)
            }
        }
    }
}

/// Color reduction on, at the settings' thresholds (f_8074b470)
void BeginColorReduction(const agl::GraphicsSettings& settings) {
    if ((settings.flags & agl::GraphicsSettings::Flag_ColorReduction) != 0) StopForColorReduction();
}

}  // namespace

void GpuTimestampSet::Create(s32 count, sead::Heap* pHeap) {
    constexpr u32 kReportSize = 0x10;
    constexpr s64 kCopies = kReportSize;
    agl::GPUMemBlockDesc desc;
    desc.size = static_cast<u64>(static_cast<s64>(count * 3));
    desc.pHeap = pHeap;
    desc.alignment = kReportSize;
    desc.kind = nn::util::ToUnderlying(agl::detail::MemoryAttribute::GpuTimestamps);
    desc.pName = "agl::perf::GPUTimeStampArray";
    memory.Allocate(desc, kCopies);
    memory.SetKind(nn::util::ToUnderlying(agl::detail::MemoryAttribute::GpuTimestamps));
    agl::detail::MemoryPool* pPool = memory.GetMemoryPool();
    NvnObjectStorage<NvnBufferBuilderObject, 0x100> builder = {};
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    gfx.BufferBuilderFill(&builder.object, agl::GetGraphicsDevice().pNvnDevice, pPool != nullptr ? pPool->GetNvnMemoryPool() : nullptr,
                          static_cast<s64>(memory.GetMemoryPoolOffset()), memory.GetSize());
    gfx.BufferInitialize(&buffer, &builder.object);

    // each report at its 16 bytes, the index running on through the three arrays
    u64 index = 0;
    auto place = [&](GpuTimestampArray& array) {
        for (u32 i = 0; i < array.count; ++i, ++index) {
            GpuTimestampReport& report = array.pReports[i];
            agl::detail::MemoryPool* pReportPool = memory.GetMemoryPool();
            const u64 offset = index * kReportSize;
            report.memory.poolSerial = pReportPool != nullptr ? pReportPool->GetSerial() : 0;
            report.memory.pPool = pReportPool;
            report.memory.pBlock = &memory;
            report.gpuAddress = gfx.BufferGetAddress(&buffer) + offset;
            report.memory.offset = (pReportPool != nullptr ? memory.GetMemoryPoolOffset() : 0) + offset;
        }
    };
    for (GpuTimestampArray* pArray : {&top, &start, &end}) {
        if (count > 0) {
            const usize size = sizeof(GpuTimestampReport) * static_cast<u32>(count);
            if (void* pMemory = agl::detail::AllocHeapMemory(pHeap, size, 8)) {
                auto* pReports = static_cast<GpuTimestampReport*>(pMemory);
                for (s32 i = 0; i < count; ++i) new (&pReports[i]) GpuTimestampReport();
                pArray->count = static_cast<u32>(count);
                pArray->pReports = pReports;
            }
        }
        place(*pArray);
    }
}

u64 GpuTimestampReport::GetCpuBase() const {
    const agl::GPUMemBlockBase* pBlock = memory.pBlock;
    if (pBlock == nullptr || pBlock->GetMemoryPool() == nullptr) return 0;
    return reinterpret_cast<u64>(pBlock->GetMemoryPool()->GetCpuAddress());
}

void GpuTimestampReport::Invalidate() const {
    constexpr u64 kCacheLine = 0x40;
    agl::detail::MemoryPool* pPool = memory.pPool;
    if (pPool == nullptr || !NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(pPool->GetNvnMemoryPool()),
                                            nn::gfx::NvnMemoryPoolFlags::CpuCached)) return;
    const u64 first = nn::util::AlignDown(memory.offset, kCacheLine);
    const u64 end = nn::util::AlignUp(memory.offset + 0x10, kCacheLine);
    nn::gfx::MemoryPool::InvalidateMappedRange(pPool->GetNvnMemoryPool(), static_cast<s64>(first), end - first);
}

u64 GpuTimestampReport::ReadNanoseconds() const {
    Invalidate();
    const u64 base = GetCpuBase();
    const void* pData = base != 0 ? reinterpret_cast<const void*>(memory.offset + base) : nullptr;
    const u64 nanoseconds =
        nn::gfx::GetResourceBackend().DeviceGetTimestampInNanoseconds(agl::GetGraphicsDevice().pGfxDevice, pData);
    Invalidate();
    return nanoseconds;
}

void GpuTimestampReport::Clear() const {
    u64* pData = reinterpret_cast<u64*>(memory.offset + GetCpuBase());
    pData[0] = 0;
    pData[1] = 0;
}

void GpuTimestampSet::Construct() {
    pVtable = engine::pGpuTimestampSetVirtuals;
    for (GpuTimestampArray* pArray : {&top, &start, &end}) {
        pArray->count = 0;
        pArray->pReports = nullptr;
        pArray->next = 0;
    }
    memory.Construct(agl::s_RecordMemoryVirtuals, nullptr);   // (the class Destruct leaves is its base)
}

// agl_gpu_timestamp_set_delete
void GpuTimestampSet::Delete() {
    Destruct();
    engine::heap_delete(this, sizeof(GpuTimestampSet));
}

void GpuTimestampSet::Destruct() {
    *reinterpret_cast<const void**>(this) = engine::pGpuTimestampSetVirtuals;
    GpuTimestampArray* const arrays[] = {&top, &start, &end};
    for (GpuTimestampArray* pArray : arrays) {
        if (pArray->pReports == nullptr) continue;
        sead::FreeOnHeap(pArray->pReports, nullptr);
        pArray->pReports = nullptr;
        pArray->count = 0;
    }
    nn::gfx::Buffer::Finalize(&buffer);
    *reinterpret_cast<const void**>(&memory) = engine::pGpuTimestampMemoryVirtuals;
    memory.Destruct();
}

void GpuTimestampSet::Clear(u32 index) {
    top.Get(index).Clear();
    start.Get(index).Clear();
    end.Get(index).Clear();
}

void GpuTime::PushSample(const Sample& sample) {
    s32 count = sampleCount;
    if (capacity <= count) {
        if (count != 0) sampleCount = --count;
        if (capacity <= count) return;
    }
    const s32 front = position > 0 ? position : capacity;
    position = front - 1;
    sampleCount = count + 1;
    pSamples[(front - 1) - (front <= capacity ? 0 : capacity)] = sample;
}

void GpuTime::AddSample() {
    const f32 now = time;
    const s32 count = sampleCount;
    if (count <= 2) {
        PushSample({now, now, now, 0.0f, 0.0f, now});
        return;
    }
    const auto at = [&](s32 k) -> const Sample& {
        const s32 i = position + k;
        return pSamples[i - (i < capacity ? 0 : capacity)];
    };
    f32 average3 = now;
    f32 average5 = now;
    if (count >= 5) {
        const f32 sum3 = now + at(0).time + at(1).time;
        const f32 sum5 = sum3 + at(2).time + at(3).time;
        average3 = sum3 / 3.0f;
        average5 = sum5 / 5.0f;
    }
    const Sample& last = at(0);
    const f32 lastAverage3 = last.average3;
    const f32 lastChange = last.change;
    s32 newCount = count;
    if (count >= capacity) {
        newCount = count - 1;
        sampleCount = newCount;
        if (count > capacity) return;
    }
    const f32 change = average3 - lastAverage3;
    const f32 changeOfChange = change - lastChange;
    const s32 front = position < 1 ? capacity : position;
    position = front - 1;
    sampleCount = newCount + 1;
    Sample& sample = pSamples[(front - 1) - (front > capacity ? capacity : 0)];
    sample = {now, average3, average5, change, changeOfChange, (now + change) + (change + changeOfChange)};
}

void GpuTimes::Update() {
    if (!NN_UTIL_HAS_ANY(flags, GpuTimesFlag::On)) {
        times[0].micros = times[0].time = 0.0f;
        times[1].micros = times[1].time = 0.0f;
        return;
    }
    const u32 next = currentFrame + 1 >= frameCount ? 0 : currentFrame + 1;
    currentFrame = next;
    GpuTime& time = Get(next);
    GpuTimestampFrame& frame = *pRead;
    GpuTimestampSet& set = frame.set;
    GpuTimesFlag newFlags;
    if (nn::util::HasAll(frame.reported, TimestampsReported::Start | TimestampsReported::End)) {
        const u64 endNs = set.end.pReports[0].ReadNanoseconds();
        const u64 startNs = set.start.pReports[0].ReadNanoseconds();
        const f32 micros = static_cast<f32>(endNs - startNs) * kMicrosPerNanosecond;
        time.micros = micros;
        time.time = micros * 100.0f / kFrameMicros;
        set.top.pReports[0].Clear();
        set.start.pReports[0].Clear();
        set.end.pReports[0].Clear();
        frame.reported = TimestampsReported::None;
        newFlags = flags | GpuTimesFlag::HasTime;
    } else {
        set.Clear(0);
        frame.reported = TimestampsReported::None;
        newFlags = flags & ~GpuTimesFlag::HasTime;
    }
    flags = newFlags;
    GpuTimestampFrame* const pWasRead = pRead;
    pRead = pRecord;
    pRecord = pSpare;
    pSpare = pWasRead;
    time.AddSample();
}

GpuTimes& GetGpuTimes() { return *engine::pGpuTimes; }

void DrawGpuTimesItem(GpuTimesItemOwner& owner, agl::lyr::LayerStep& step) {
    agl::DrawHolder& holder = *step.pHolder;
    const agl::GraphicsSettings& tiled = agl::GetGraphicsSettings();
    const bool isMeasured = (owner.pSettings->flags & GpuTimesItemOwner::Settings::Flag_GpuTime) != 0;
    if (step.step == 1) {
        if (!isMeasured) return;
        GpuTimes& times = GetGpuTimes();
        if (NN_UTIL_HAS_ANY(times.flags, GpuTimesFlag::On)) {
            GpuTimestampFrame& frame = *times.pRecord;
            nn::gfx::CommandBuffer(holder.pCommands).ReportCounter(nn::gfx::CounterType::Timestamp, frame.set.end.pReports[0].gpuAddress);
            frame.reported |= TimestampsReported::End;
        }
        if ((tiled.flags & kTiledCacheInFrame) != 0) nn::gfx::CommandBuffer(holder.pCommands).SetTiledCacheAction(kTiledCacheDisable);
        if ((tiled.flags & agl::GraphicsSettings::Flag_ColorReduction) != 0) StopForColorReduction();
        return;
    }
    if (step.step != 0 || !isMeasured) return;
    agl::RenderManager& manager = agl::GetRenderManager();
    if ((tiled.flags & kTiledCacheInFrame) != 0) {
        nn::gfx::CommandBuffer cmd(holder.pCommands);
        cmd.SetTiledCacheAction(kTiledCacheEnable);
        cmd.SetTiledCacheTileSize(tiled.tileWidth, tiled.tileHeight);
    }
    BeginColorReduction(tiled);
    if (NN_UTIL_HAS_ANY(manager.flags, agl::ManagerFlag::StartBarrier)) {
        const bool isAll = NN_UTIL_HAS_ANY(manager.memoryFlags, agl::ManagerMemoryFlag::WholeBarrier);
        NvnCommandBufferObject* pCmd = holder.pCommands;
        nn::gfx::CommandBuffer(pCmd).Barrier(isAll ? kBarrierBitsAll : kBarrierBits);   // f_834c00f0
    }
    BindSlotTextures(manager, holder);
    BindSlotBlocks(manager, holder);
    GpuTimes& times = GetGpuTimes();
    if (NN_UTIL_HAS_ANY(times.flags, GpuTimesFlag::On)) {
        GpuTimestampFrame& frame = *times.pRecord;
        nn::gfx::CommandBuffer(holder.pCommands).ReportCounter(nn::gfx::CounterType::TimestampTop, frame.set.top.pReports[0].gpuAddress);
        nn::gfx::CommandBuffer(holder.pCommands).ReportCounter(nn::gfx::CounterType::Timestamp, frame.set.start.pReports[0].gpuAddress);
        frame.reported |= TimestampsReported::Start;
    }
}

f32 GpuTime::GetLastTime() const {
    if (sampleCount == 0) return time;
    return pSamples[position - (position < capacity ? 0 : capacity)].time;
}

void GpuTime::Clear() {
    position = 0;
    sampleCount = 0;
}

void GpuTimeResolution::Adjust(f32 timeLeft) {
    const f32 step = timeLeft * kResolutionStep;
    ratio += step * (step < 0.0f ? gainDown * scaleDown : gainUp * scaleUp);
    if (ratioMin >= 1.0f) ratioMin = kLargestRatioMin;
    if (ratio < ratioMin) ratio = ratioMin;
    if (ratio > 1.0f) ratio = 1.0f;
}

void DynamicResolution::UpdateState(DynamicResolutionFrame& frame, u32 index) {
    using Frame = DynamicResolutionFrame;
    const bool isCurrent = currentFrame == index;
    const bool isActive = (frame.history & Frame::History_BeforeLast) != 0;
    frame.history = static_cast<u8>(frame.history << 1 | (isCurrent ? Frame::History_Last : 0));
    GpuTime& gpuTime = GetGpuTimes().Get(index);
    if (isActive) {
        frame.time = gpuTime.time;
        frame.lastTime = gpuTime.GetLastTime();
    }
    const f32 time = NN_UTIL_HAS_ANY(flags1d, DynamicResolutionFlag1d::LastTime) ? frame.lastTime : frame.time;
    const f32 timeLeft = budget - time;
    const f32 difference = timeLeft < 0.0f ? -timeLeft : timeLeft;
    const bool canTryFeature = (actionMask & Action_Feature) != 0;
    const bool canTryValue = (actionMask & Action_Value) != 0;

    bool isCleared = false;
    s32 next = frame.nextState;
    for (;;) {
        switch (next) {
            case Frame::State_Full:
                if (!isActive) break;
                if (timeLeft > 0.0f) {
                    next = frame.nextState = Frame::State_Steady;
                } else if (canTryValue && frame.value > 0.0f) {
                    frame.value = 0.0f;
                    isCleared = true;
                } else if (canTryFeature && (frame.isFeatureOff & 1) == 0) {
                    frame.isFeatureOff = 1;
                    isCleared = true;
                } else {
                    next = frame.nextState = Frame::State_Resolution;
                }
                break;
            case Frame::State_Steady:
                if (!isActive) break;
                if (timeLeft < 0.0f) {
                    next = frame.nextState = Frame::State_Full;
                } else if (canTryFeature && frame.isFeatureOff == 1 && frame.featureCost < timeLeft) {
                    next = frame.nextState = Frame::State_TryFeature;
                } else if (canTryValue && frame.value == 0.0f && frame.valueCost < timeLeft) {
                    next = frame.nextState = Frame::State_TryValue;
                }
                break;
            case Frame::State_TryFeature:
                isCleared = true;
                if (frame.step == 0) {
                    if (isCurrent) {
                        frame.isFeatureOff = 0;
                        frame.step = 1;
                        frame.timeBefore = frame.time;
                    }
                } else if (frame.step == 1) {
                    frame.isFeatureOff = 1;
                    frame.step = 2;
                } else if (frame.step == 2) {
                    const f32 cost = frame.time - frame.timeBefore + costMargin;
                    if (frame.featureCostMin < cost) frame.featureCost = cost;
                    frame.step = 3;
                } else if (frame.step == 3) {
                    if (!isActive) break;
                    if (frame.isFeatureOff == 1 && frame.featureCost < timeLeft) {
                        frame.isFeatureOff = 0;
                    } else {
                        next = frame.nextState = Frame::State_Steady;
                    }
                    frame.step = kLastStep;
                } else if (frame.step != kLastStep || isActive) {
                    next = frame.nextState = Frame::State_Steady;
                }
                break;
            case Frame::State_TryValue:
                isCleared = true;
                if (frame.step == 0) {
                    if (isCurrent) {
                        frame.value = kTriedValue;
                        frame.step = 1;
                        frame.timeBefore = frame.time;
                    }
                } else if (frame.step == 1) {
                    frame.value = 0.0f;
                    frame.step = 2;
                } else if (frame.step == 2) {
                    const f32 cost = frame.time - frame.timeBefore + costMargin;
                    if (frame.valueCostMin < cost) frame.valueCost = cost;
                    frame.step = 3;
                } else if (frame.step == 3) {
                    if (!isActive) break;
                    if (frame.value == 0.0f && frame.valueCost < timeLeft) {
                        frame.value = kTriedValue;
                    } else {
                        next = frame.nextState = Frame::State_Steady;
                    }
                } else if (frame.step != kLastStep || isActive) {
                    next = frame.nextState = Frame::State_Steady;
                }
                break;
            case Frame::State_Resolution:
                if (!isActive ||
                    (NN_UTIL_HAS_ANY(flags1d, DynamicResolutionFlag1d::DeadZone) && difference < deadZone)) break;
                frame.resolution.Adjust(timeLeft);
                if (frame.resolution.ratio == 1.0f) frame.nextState = Frame::State_Steady;
                next = frame.nextState;
                break;
            default:
                break;
        }
        const s32 before = frame.state;
        frame.state = next;
        if (before == next) break;
        frame.step = 0;
    }
    if (isCleared) gpuTime.Clear();
}

void DynamicResolution::AddRecord(DynamicResolutionFrame& frame, u32 index) {
    using Record = DynamicResolutionFrame::Record;
    Record& record = frame.GetRecord();
    record.time = static_cast<u8>(static_cast<s32>(frame.time));
    record.featureCost = static_cast<u8>(static_cast<s32>(frame.featureCost));
    record.valueCost = static_cast<u8>(static_cast<s32>(frame.valueCost));
    record.ratio = static_cast<u8>(static_cast<s32>(frame.resolution.ratio * 100.0f));

    constexpr u8 set = Record::Flag_Current | Record::Flag_Active | Record::Flag_ValueOff | 1u << Record::FlagBit_FeatureOff |
                       Record::Flag_LowResolution;
    u8 value = static_cast<u8>(frame.isFeatureOff << Record::FlagBit_FeatureOff);
    if (currentFrame == index) value |= Record::Flag_Current;
    // (the history has this update's bit too by now)
    if ((frame.history & DynamicResolutionFrame::History_BeforeLast << 1) != 0) value |= Record::Flag_Active;
    if (frame.value == 0.0f) value |= Record::Flag_ValueOff;
    if (frame.resolution.ratio != 1.0f) value |= Record::Flag_LowResolution;
    record.flags = static_cast<u8>((record.flags & ~set) | value);
}

void DynamicResolution::Update(s32 pipelineCount, RenderPipeline* const* ppPipelines) {
    const GpuTimes& gpuTimes = GetGpuTimes();
    currentFrame = gpuTimes.currentFrame;

    for (s32 index = 0; index < frameCount && static_cast<u32>(index) < gpuTimes.frameCount; ++index) {
        DynamicResolutionFrame& frame = pFrames[index];
        const bool isOn = NN_UTIL_HAS_ANY(flags, DynamicResolutionFlag::On);
        for (s32 i = 0; i < frame.actionCount; ++i) {
            for (s32 k = 0; k < pipelineCount; ++k) frame.ppActions[i]->Begin(k, *ppPipelines[k], isOn);
        }
        if (!isOn) {
            for (s32 i = 0; i < frame.actionCount; ++i) {
                for (s32 k = 0; k < pipelineCount; ++k) frame.ppActions[i]->Reset(k, *ppPipelines[k]);
            }
            return;
        }

        UpdateState(frame, static_cast<u32>(index));
        for (s32 i = 0; i < frame.actionCount; ++i) {
            GpuTimeAction& action = *frame.ppActions[i];
            action.Update();
            const bool isUsed = (actionMask >> (i & 31) & 1) != 0;
            for (s32 k = 0; k < pipelineCount; ++k) {
                if (isUsed) action.Apply(k, *ppPipelines[k]);
                else action.Reset(k, *ppPipelines[k]);
            }
        }
        AddRecord(frame, static_cast<u32>(index));
    }

    for (s32 i = 0; i < frameCount; ++i) {
        const u32 next = pFrames[i].recordIndex + 1;
        pFrames[i].recordIndex = next < static_cast<u32>(DynamicResolutionFrame::RecordCount) ? next : 0;
    }
}

}  // namespace gsys
