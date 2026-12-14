#include "agl/agl_DisplayFrame.h"
#include "agl/agl_DrawRecord.h"
#include "nn/util/util_MinMax.h"

#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "engine/engine_System.h"
#include "nn/os/os_Event.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Tick.h"
#include "nn/vi/vi_Display.h"
#include "ounce/ounce_Diagnostics.h"

namespace agl {

namespace {

constexpr u64 kForever = ~0ull;
constexpr u32 kInvalidWaitIndex = ~0u;
constexpr u32 kEventWaitEqual = 0;
constexpr u32 kEventSignalCpu = 0;
constexpr u32 kFenceAllCommands = 0;
constexpr s32 kMaxClampedFps = 60;
constexpr s64 kNsPerSecond = 1000000000;
constexpr s32 kClearColorDepth = 3;
constexpr s64 kPresentThreadMessage_Submit = 1;
constexpr s32 kBlockType_Block = 0;

void UpdateWindowFormatForHdr(BlitWindow& window, bool enableHdr, bool useScrgb) {
    if (enableHdr) {
        if (window.format == nn::gfx::NvnFormat::Rgba16f || window.format == nn::gfx::NvnFormat::Rgb10a2) return;
        window.format = useScrgb ? nn::gfx::NvnFormat::Rgba16f : nn::gfx::NvnFormat::Rgb10a2;
        window.formatDirty = 1;
        return;
    }
    if (window.format != nn::gfx::NvnFormat::Rgb10a2 && window.format != nn::gfx::NvnFormat::Rgba16f) return;
    window.format = nn::gfx::NvnFormat::Rgba8;
    window.formatDirty = 1;
}

void StepDisplayState(DisplayFrame& frame) {
    using State = DisplayFrame::State;
    using Req = DisplayFrame::StateRequest;
    const u32 s = static_cast<u32>(frame.state);
    switch (frame.stateRequest) {
    case Req::None:
        if (frame.state == State::Resuming) frame.state = State::Paused;
        else if (frame.state == State::Stopping) frame.state = State::Active;
        return;
    case Req::Resume:
        if ((s & ~2u) == 0) frame.state = State::Resuming;
        frame.stateRequest = Req::None;
        return;
    case Req::Pause:
        if ((s | 2u) == 3u) frame.state = State::Stopping;
        frame.stateRequest = Req::None;
        return;
    default:
        frame.stateRequest = Req::None;
        return;
    }
}

void UpdateActiveTextureCount(DisplayFrame& frame) {
    BlitWindow& window = *frame.pWindow;
    if (frame.isFenceBeforeAcquire == 1) {
        if (frame.vsyncFreeRun == 1 && window.numActiveTextures != 2) window.SetNumActiveTextures(2);
        return;
    }
    if (frame.activeTextureMode == DisplayFrame::ActiveTextureMode::Auto) {
        if (window.numActiveTextures != 2) {
            if (frame.gpuTime >= frame.gpuThresholdLow &&
                (frame.acquireEndTick - frame.acquireStartTick) <= frame.gpuThresholdHigh && window.texture != 1) {
                window.SetNumActiveTextures(2);
            }
        } else if (frame.gpuTime > frame.gpuThresholdLow) {
            window.SetNumActiveTextures(3);
        }
        return;
    }
    if (frame.activeTextureMode == DisplayFrame::ActiveTextureMode::Double) {
        if (window.numActiveTextures != 2) window.SetNumActiveTextures(2);
    } else if (frame.activeTextureMode == DisplayFrame::ActiveTextureMode::Triple) {
        if (window.numActiveTextures != 3) window.SetNumActiveTextures(3);
    }
    window.cropDirty = 0;
    frame.activeTextureMode = DisplayFrame::ActiveTextureMode::Auto;
}

}  // namespace

void PrimaryQueue::BeginPrimaryGate() {
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    nn::gfx::CommandBuffer cmd(pImmediateCommands);

    const u64 cmdOffset = static_cast<u64>(recordIndex) * primaryCommandSize;
    cmd.AddCommandMemory(pPrimaryCommandPool, cmdOffset, primaryCommandSize);
    cmd.AddControlMemory(pPrimaryControlMemory, primaryControlSize);
    engine::NameGateList();
    cmd.BeginRecording();

    NvnEventObject& event = GetRecordEvent();
    gfx.EventSignal(&event, kEventSignalCpu, 0u);
    cmd.WaitEvent(&event, kEventWaitEqual, 1u);

    const u64 counterAddress = nn::gfx::Buffer::GetAddress(GetRecordCounterBuffer());
    cmd.ReportCounter(static_cast<u32>(nn::gfx::CounterType::TimestampTop), counterAddress);

    if ((submitPreviousGate & 1u) != 0) {
        const u64 handle = cmd.EndRecording();
        const u64 cmdUsed = cmd.GetCommandMemoryUsed();
        const u64 ctrlUsed = cmd.GetControlMemoryUsed();
        cmd.AddCommandMemory(pPrimaryCommandPool, cmdOffset + cmdUsed, primaryCommandSize - cmdUsed);
        cmd.AddControlMemory(static_cast<u8*>(pPrimaryControlMemory) + ctrlUsed, primaryControlSize - ctrlUsed);
        nn::gfx::Queue::SubmitCommands(pQueue, 1, &handle);
        cmd.BeginRecording();
    }

    cmd.SetSamplerPool(pPrimarySamplerPool);
    cmd.SetTexturePool(pPrimaryTexturePool);
    cmd.SetShaderScratchMemory(pScratchPool, 0, scratchSize);
}

void PrimaryQueue::SignalPrimaryEvent() {
    nn::gfx::GetResourceBackend().EventSignal(&GetRecordEvent(), kEventSignalCpu, 1u);
}

void DisplayFrame::Present() {
    if (!CanPresentWindow()) return;
    if (presentCallback != engine::GuestCode{}) CallPresentCallback(presentCallback);
    nn::gfx::GetResourceBackend().QueuePresentTexture(GetGraphicsDevice().pQueue, pWindow->pNvnWindow,
                                                      static_cast<s32>(pWindow->texture));
    pWindow->lastPresentedTexture = pWindow->texture;
    pWindow->RecreateIfDirty();
}

void DisplayFrame::ReadGpuTimestamps() {
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    const GraphicsDevice& device = GetGraphicsDevice();
    const u8* pData = device.GetWaitCounterData();
    gfx.DeviceGetTimestampInNanoseconds(device.pGfxDevice, pData);
    const u64 endNs = gfx.DeviceGetTimestampInNanoseconds(device.pGfxDevice, pData + 0x10);
    const s64 endTick = static_cast<s64>((static_cast<__int128>(endNs) * nn::os::GetSystemTickFrequency()) / kNsPerSecond);
    const s64 elapsed = endTick - frameStartTick;
    gpuElapsedTicks = elapsed;
    maxFrameTicks = callbackTicks > elapsed ? callbackTicks : elapsed;
}

void DisplayFrame::SubmitPresent() {
    if (!IsRunning()) {
        nn::os::SignalEvent(reinterpret_cast<nn::os::EventType*>(presentDoneEvent));
        return;
    }

    GraphicsDevice& device = GetGraphicsDevice();
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    nn::os::LockMutex(&device.queueMutex);
    gfx.QueueWaitSync(device.pQueue, pWindow->pAcquireSync);
    isPresented = 1;

    if (submitter.IsNoDummy()) {
        submitter.Invoke(device.pQueue, &device.lastCommandHandle);
    } else {
        nn::gfx::Queue::SubmitCommands(device.pQueue, 1, &device.lastCommandHandle);
    }

    nn::gfx::Queue::FenceSync(device.pQueue, device.GetRecordFence(), kFenceAllCommands, 0);
    nn::gfx::Queue::Flush(device.pQueue);

    const bool isHdr = hdrEnabled == 1 && hdrAllowed != 0;
    UpdateWindowFormatForHdr(*pWindow, isHdr, hdrScrgb != 0);
    if (isHdr) {
        nn::vi::SetLayerNextHdrStandardContentLuminanceRangeMetadata(pLayer, 0, hdrPaperWhiteScaled);
        nn::vi::SetLayerNextHdrExtendedContentLuminanceRangeMetadata(pLayer, 0, hdrNits);
        nn::vi::SetLayerNextHdrContentGamutMetadata(pLayer, hdrGamutChoice == 0 ? 1u : 0u);
        nn::vi::SetLayerNextHdrToSdrToneMappingMetadata(pLayer, 0);
    }

    if (waitsGpuEvent == 1) {
        const s64 sleepSpan = nn::os::ConvertToTimeSpan(nn::os::GetSystemTickFrequency() / 1000);
        while (gfx.EventGetValue(&device.GetRecordEvent()) != 1) nn::os::SleepThread(sleepSpan);
    }

    QueuePresent();
    nn::os::UnlockMutex(&device.queueMutex);
    nn::os::SignalEvent(reinterpret_cast<nn::os::EventType*>(presentDoneEvent));
}

void DisplayFrame::RunPresentThread(sead::Thread*, s64) { SubmitFrame(); }

void FrameSubmitter::InvokeFunction(NvnQueueObject* pQueue, u64* pCommandHandle) {
    if (function != engine::GuestCode{}) CallFunction(function, pQueue, pCommandHandle);
}

bool FrameSubmitter::IsNoDummyOwn() const { return true; }   // (f_836cfdd0: mov w0, #1)

void DisplayFrame::WaitVsync() {
    nn::os::WaitSystemEvent(reinterpret_cast<nn::os::SystemEventType*>(vsyncEvent));
    if (vsyncFreeRun != 0 || targetFps >= kMaxClampedFps || targetFps <= 0) return;
    const s64 minTicks = (nn::os::GetSystemTickFrequency() * 9) / (10 * targetFps);
    while (nn::os::GetSystemTick() - frameStartTick < minTicks)
        nn::os::WaitSystemEvent(reinterpret_cast<nn::os::SystemEventType*>(vsyncEvent));
}

void DisplayFrame::EndWaitAndGate() {
    if (IsSuspended()) {
        if (targetFps > 0) {
            const s64 frameTicks = nn::os::GetSystemTickFrequency() / targetFps;
            const s64 rem = (frameStartTick + frameTicks) - nn::os::GetSystemTick();
            if (rem >= 1) nn::os::SleepThread(nn::os::ConvertToTimeSpan(rem));
        }
        return;
    }

    GraphicsDevice& device = GetGraphicsDevice();
    if (!IsRunning()) {
        if (vsyncWaitEnabled != 0) WaitVsync();
        device.SignalPrimaryEvent();
        return;
    }

    const u32 waitIdx = device.waitIndex;
    if (syncCallback != engine::GuestCode{}) {
        const s64 t0 = nn::os::GetSystemTick();
        CallSyncCallback(syncCallback, 0);
        callbackTicks += nn::os::GetSystemTick() - t0;
    }

    if (isFenceBeforeAcquire == 1) {
        if (waitIdx != kInvalidWaitIndex) nn::gfx::Sync::Wait(device.GetWaitFence(), kForever);
        gateEndTick = nn::os::GetSystemTick();
        if (CanPresentWindow()) {
            gpuTime = gateEndTick - acquireEndTick;
            acquireStartTick = nn::os::GetSystemTick();
            nn::gfx::Sync::Wait(pWindow->pAcquireSync, kForever);
            acquireEndTick = nn::os::GetSystemTick();
        } else {
            WaitVsync();
        }
    } else {
        if (CanPresentWindow()) nn::gfx::Sync::Wait(pWindow->pAcquireSync, kForever);
        else WaitVsync();
        if (waitIdx != kInvalidWaitIndex) nn::gfx::Sync::Wait(device.GetWaitFence(), kForever);
        if (activeTextureMode != ActiveTextureMode::Auto) {
            isFenceBeforeAcquire = 1;
            if (activeTextureMode == ActiveTextureMode::ForceDouble) activeTextureMode = ActiveTextureMode::Auto;
        }
    }

    if (waitIdx != kInvalidWaitIndex) {
        s64 t0 = 0;
        if (syncCallback != engine::GuestCode{}) {
            t0 = nn::os::GetSystemTick();
            CallSyncCallback(syncCallback, 1);
        }
        UpdateGpuTime();
        if (syncCallback != engine::GuestCode{}) callbackTicks += nn::os::GetSystemTick() - t0;
    }

    device.SignalPrimaryEvent();
    if (ounce::WorldFrozen()) WaitFrameDone();
}

// Test-only, while the world is frozen (DEVIATION(world-freeze)): the frame's present submitted (SubmitPresent sets
// isPresented under the queue's lock and holds it to its present) and all its GPU work done, its reports in memory,
// before the next frame starts, so that what the CPU reads of the GPU's answers (the depth grid, the occlusion queries'
// reports) is the last frame's in every frame of every run, not the frame's before as the GPU's pace gives it
void DisplayFrame::WaitFrameDone() {
    OUNCE_DEVIATION(world-freeze);
    GraphicsDevice& device = GetGraphicsDevice();
    const s64 sleepSpan = nn::os::ConvertToTimeSpan(nn::os::GetSystemTickFrequency() / 10000);
    const s64 limit = nn::os::GetSystemTick() + nn::os::GetSystemTickFrequency() * 2;
    while (__atomic_load_n(&isPresented, __ATOMIC_ACQUIRE) == 0) {
        if (nn::os::GetSystemTick() > limit) return;   // (no present: the frame is not shown)
        nn::os::SleepThread(sleepSpan);
    }
    nn::os::LockMutex(&device.queueMutex);
    nn::os::UnlockMutex(&device.queueMutex);
    ounce::FinishGpu();
}

void DisplayFrame::WaitPresentAcquire() {
    nn::os::WaitEvent(reinterpret_cast<nn::os::EventType*>(presentDoneEvent));
    if (!IsSuspended()) StepDisplayState(*this);
    if (IsRunning() && CanPresentWindow()) {
        UpdateActiveTextureCount(*this);
        if (!IsSuspended()) {
            GraphicsDevice& device = GetGraphicsDevice();
            pWindow->AcquireTexture(device.waitIndex, device.recordIndex, device.ringCount);
        }
    }
    if (pWindow != nullptr) pWindow->ApplyCropIfDirty();
}

void DisplayFrame::ProcDraw() {
    if (IsSuspended()) {
        nn::os::SignalEvent(reinterpret_cast<nn::os::EventType*>(presentDoneEvent));
        return;
    }
    if (drawBoundaryCallback != engine::GuestCode{}) CallDrawBoundaryCallback(drawBoundaryCallback, 1);
    isPresented = 0;
    {
        DrawHolder holder;
        GraphicsDevice& device = GetGraphicsDevice();
        device.isRecording = 1;
        device.BeginPrimaryGate();
        if (pFrameBuffer != nullptr) {
            pFrameBuffer->BindFrame(holder);
            ClearFrameBuffer(kClearColorDepth);
        }

        // (the method tree manager as its own class: the type object, made at its first use, is that class's)
        if (hr_pDrawTreeTag == nullptr) hr_pDrawTreeTag = engine::pDrawTreeTagValue;
        u8* pRoot = static_cast<u8*>(pMethodTreeMgr->Cast(reinterpret_cast<const sead::RuntimeTypeInfo*>(&hr_pDrawTreeTag)));
        void* pTreeMutex = *reinterpret_cast<void* const*>(pRoot + 0x248);
        if (pTreeMutex != nullptr) nn::os::LockMutex(static_cast<nn::os::MutexType*>(pTreeMutex));
        engine::sead_method_tree_call(pRoot + 0x1d8);
        if (pTreeMutex != nullptr) nn::os::UnlockMutex(static_cast<nn::os::MutexType*>(pTreeMutex));

        if (pFrameBuffer != nullptr) pFrameBuffer->UnbindFrame(holder);
        if (const RenderBuffer* pTarget = pWindowBlit != nullptr ? pWindowBlit : pFrameBuffer; pTarget != nullptr) {
            pTarget->CopyToWindow(holder, *pWindow);
        }

        const u64 counterAddr = nn::gfx::Buffer::GetAddress(device.GetRecordCounterBuffer());
        nn::gfx::CommandBuffer cmd(device.pImmediateCommands);
        cmd.ReportCounter(static_cast<u32>(nn::gfx::CounterType::Timestamp), counterAddr + 0x10);
        device.lastCommandHandle = cmd.EndRecording();
        device.maxCommandUsed = nn::util::Max(device.maxCommandUsed, cmd.GetCommandMemoryUsed());
        device.maxControlUsed = nn::util::Max(device.maxControlUsed, cmd.GetControlMemoryUsed());
        device.isRecording = 0;

        if ((waitsGpuEvent & 1) == 0) SubmitFrame();
    }

    if (waitsGpuEvent == 1) pPresentThread->SendMessage(kPresentThreadMessage_Submit, kBlockType_Block);

    // (the default debug font's ring: what the last frame wrote stays in use, the sizes brought back into the ring
    // before they wrap, a full buffer cleared)
    if (record::DefaultDebugFont* pFont = record::s_pDefaultDebugFont; pFont != nullptr) {
        u32 frameEnd = pFont->frameEndSize;
        pFont->inUseFrom = frameEnd;
        pFont->frameEndSize = pFont->writtenSize;
        if (frameEnd + pFont->bufferSize < frameEnd) {
            frameEnd %= pFont->bufferSize;
            pFont->inUseFrom = frameEnd;
            pFont->writtenSize = frameEnd;
        }
        pFont->flags = {};
    }

    if (drawBoundaryCallback != engine::GuestCode{}) CallDrawBoundaryCallback(drawBoundaryCallback, 0);
}

}  // namespace agl
