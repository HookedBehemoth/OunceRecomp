#include "agl/agl_DisplayFrame.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_DriverQueues.h"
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
#include "nn/gfx/gfx_Window.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Tick.h"
#include "nn/vi/vi_Display.h"
#include "ounce/ounce_Diagnostics.h"
#include "ounce/ounce_LoadHold.h"

namespace agl {

namespace {

constexpr u32 kInvalidWaitIndex = ~0u;
constexpr s32 kMaxClampedFps = 60;
constexpr s64 kNsPerSecond = 1000000000;

void WaitForGpu(const nn::gfx::Sync& fence) {
    const ounce::FrameWait wait;
    fence.Wait();
}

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
    nn::gfx::CommandBuffer cmd(pImmediateCommands);

    cmd.BeginRecording({.kind = nn::gfx::CommandListKind::Gate});

    nn::gfx::Event& event = GetRecordEvent();
    event.Signal(0);
    cmd.WaitEvent(event, 1);

    const u64 counterAddress = nn::gfx::Buffer::GetAddress(GetRecordCounterBuffer());
    cmd.ReportCounter(nn::gfx::CounterType::TimestampTop, counterAddress);

    if ((submitPreviousGate & 1u) != 0) {
        pQueue->Submit(cmd.EndRecording());
        cmd.ContinueRecording();
    }

    cmd.SetShaderScratchMemory(pScratchPool, 0, scratchSize);
}

void PrimaryQueue::SignalPrimaryEvent() { GetRecordEvent().Signal(1); }

void DisplayFrame::Present() {
    if (!CanPresentWindow()) return;
    if (presentCallback != engine::GuestCode{}) CallPresentCallback(presentCallback);
    pWindow->pTurns->Present(*GetGraphicsDevice().pQueue, static_cast<s32>(pWindow->texture));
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
    nn::os::LockMutex(&device.queueMutex);
    isPresented = 1;

    if (hasDriverQueues) {
        driver::DriverQueues::SubmitWaitingAndFrame(device.pQueue, &device.lastCommands);
    } else {
        device.pQueue->Submit(device.lastCommands);
    }
    device.pQueue->Fence(device.GetRecordFence());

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
        while (device.GetRecordEvent().GetValue() != 1) nn::os::SleepThread(sleepSpan);
    }

    QueuePresent();
    nn::os::UnlockMutex(&device.queueMutex);
    nn::os::SignalEvent(reinterpret_cast<nn::os::EventType*>(presentDoneEvent));
}

void DisplayFrame::RunPresentThread(sead::Thread*, s64) { SubmitFrame(); }

void DisplayFrame::WaitVsync() {
    const ounce::FrameWait wait;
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
        if (waitIdx != kInvalidWaitIndex) WaitForGpu(device.GetWaitFence());
        gateEndTick = nn::os::GetSystemTick();
        if (CanPresentWindow()) {
            gpuTime = gateEndTick - acquireEndTick;
            // (the console waits here for the window texture that AcquireTexture gave: it waits itself)
            acquireStartTick = nn::os::GetSystemTick();
            acquireEndTick = nn::os::GetSystemTick();
        } else {
            WaitVsync();
        }
    } else {
        if (!CanPresentWindow()) WaitVsync();
        if (waitIdx != kInvalidWaitIndex) WaitForGpu(device.GetWaitFence());
        if (activeTextureMode != ActiveTextureMode::Auto) {
            isFenceBeforeAcquire = 1;
            if (activeTextureMode == ActiveTextureMode::ForceDouble) activeTextureMode = ActiveTextureMode::Auto;
        }
    }

    ounce::HoldForLoads();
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
    if (ounce::WorldFrozen() || ounce::AreLoadsHeld()) WaitFrameDone();
}

// Test-only, while the world is frozen and in a run whose loads are held (DEVIATION(world-freeze), load-hold): the frame's present submitted (SubmitPresent sets
// isPresented under the queue's lock and holds it to its present) before the next frame starts: a scenario counts its waits
// in presents, which are then the game's frames. And all its GPU work done, its reports in memory, before the CPU reads one
// of the GPU's answers (the depth grid, the light sums, the foliage's counts), so that it is the last frame's in every
// frame of every run, not the frame's before as the GPU's pace gives it: frozen here, else at the next frame's first read
// (UniformBlock::AskCpuRead), which leaves the GPU the time of the game's logic
void DisplayFrame::WaitFrameDone() {
    OUNCE_DEVIATION(world-freeze);
    const ounce::FrameWait wait;
    GraphicsDevice& device = GetGraphicsDevice();
    const s64 sleepSpan = nn::os::ConvertToTimeSpan(nn::os::GetSystemTickFrequency() / 10000);
    constexpr s64 kStuckSeconds = 60;
    const s64 limit = nn::os::GetSystemTick() + nn::os::GetSystemTickFrequency() * kStuckSeconds;
    while (__atomic_load_n(&isPresented, __ATOMIC_ACQUIRE) == 0) {
        if (nn::os::GetSystemTick() > limit) engine::Fatal("a test run's frame is not presented a minute after its end");
        nn::os::SleepThread(sleepSpan);
    }
    nn::os::LockMutex(&device.queueMutex);
    nn::os::UnlockMutex(&device.queueMutex);
    if (ounce::WorldFrozen()) ounce::FinishGpu();
    else ounce::MarkGpuAnswers();
}

void DisplayFrame::WaitPresentAcquire() {
    {
        const ounce::FrameWait wait;
        nn::os::WaitEvent(reinterpret_cast<nn::os::EventType*>(presentDoneEvent));
    }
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
            ClearFrameBuffer(sead::FrameBufferClear::Color | sead::FrameBufferClear::Depth);
        }

        // (the method tree manager as its own class: the type object, made at its first use, is that class's)
        if (sead::s_MethodTreeMgrType.pVtable == nullptr) sead::s_MethodTreeMgrType.pVtable = engine::pDrawTreeTagValue;
        sead::MethodTreeMgr* pTrees = pMethodTreeMgr->Cast(&sead::s_MethodTreeMgrType);
        nn::os::MutexType* pTreeMutex = pTrees->pTreeMutex;
        if (pTreeMutex != nullptr) nn::os::LockMutex(pTreeMutex);
        engine::sead_method_tree_call(&pTrees->drawRoot);
        if (pTreeMutex != nullptr) nn::os::UnlockMutex(pTreeMutex);

        if (pFrameBuffer != nullptr) pFrameBuffer->UnbindFrame(holder);
        if (const RenderBuffer* pTarget = pWindowBlit != nullptr ? pWindowBlit : pFrameBuffer; pTarget != nullptr) {
            pTarget->CopyToWindow(holder, *pWindow);
        }

        const u64 counterAddr = nn::gfx::Buffer::GetAddress(device.GetRecordCounterBuffer());
        nn::gfx::CommandBuffer cmd(device.pImmediateCommands);
        cmd.ReportCounter(nn::gfx::CounterType::Timestamp, counterAddr + 0x10);
        device.lastCommands = cmd.EndRecording();
        device.isRecording = 0;

        if ((waitsGpuEvent & 1) == 0) SubmitFrame();
    }

    if (waitsGpuEvent == 1) pPresentThread->SendMessage(nn::util::ToUnderlying(PresentThreadMessage::Submit), sead::MessageQueue::BlockType::Block);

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
