#include "agl/agl_DisplayFrame.h"

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Tick.h"

namespace agl {

namespace {

constexpr u64 kForever = ~0ull;
constexpr u32 kInvalidWaitIndex = ~0u;
constexpr u32 kEventWaitEqual = 0;
constexpr u32 kEventSignalCpu = 0;
constexpr u32 kFenceAllCommands = 0;
constexpr s32 kMaxClampedFps = 60;
constexpr s64 kNsPerSecond = 1000000000;

constexpr usize kVirtual_ReadGpuTimestamps = 0x100 / 8;
constexpr usize kVirtual_EndGate = 0x118 / 8;
constexpr usize kSubmitVirtual_Submit = 0;
constexpr usize kSubmitVirtual_HasPending = 2;

void CallSyncCallback(void* pFn, u32 phase) {
    engine::CodeRegisters regs{};
    regs.wholeCount = 1;
    regs.wholes[0] = phase;
    engine::RunCode("DisplayFrame::SyncCallback", pFn, regs);
}

void CallMember0(const char* pName, void* pObj, usize slot) {
    engine::CodeRegisters regs{};
    regs.wholeCount = 1;
    regs.wholes[0] = reinterpret_cast<u64>(pObj);
    engine::RunCode(pName, engine::GetVirtual(pObj, slot), regs);
}

void UpdateWindowFormatForHdr(BlitWindow& window, bool enableHdr, bool useScrgb) {
    if (enableHdr) {
        if (window.format == BlitWindow::Format_Rgba16f || window.format == BlitWindow::Format_Rgb10a2) return;
        window.format = useScrgb ? BlitWindow::Format_Rgba16f : BlitWindow::Format_Rgb10a2;
        window.formatDirty = 1;
        return;
    }
    if (window.format != BlitWindow::Format_Rgb10a2 && window.format != BlitWindow::Format_Rgba16f) return;
    window.format = BlitWindow::Format_Rgba8;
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

void GraphicsDevice::BeginPrimaryGate() {
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    nn::gfx::CommandBuffer cmd(pImmediateCommands);

    const u64 cmdOffset = static_cast<u64>(recordIndex) * primaryCommandSize;
    cmd.AddCommandMemory(pPrimaryCommandPool, cmdOffset, primaryCommandSize);
    cmd.AddControlMemory(pPrimaryControlMemory, primaryControlSize);
    engine::NameGateList();
    cmd.BeginRecording();

    EventSlot& event = GetRecordEvent();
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

void GraphicsDevice::SignalPrimaryEvent() {
    nn::gfx::GetResourceBackend().EventSignal(&GetRecordEvent(), kEventSignalCpu, 1u);
}

void DisplayFrame::Present() {
    if (!CanPresentWindow()) return;
    if (pPresentCallback != nullptr) {
        engine::RunCode("DisplayFrame::PresentCallback", reinterpret_cast<const void*>(pPresentCallback), {});
    }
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
        engine::SignalEvent(presentDoneEvent);
        return;
    }

    GraphicsDevice& device = GetGraphicsDevice();
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    engine::LockMutex(&device.queueMutex);
    gfx.QueueWaitSync(device.pQueue, pWindow->pAcquireSync);
    isPresented = 1;

    bool submittedByHandler = false;
    if (pSubmitHandler != nullptr) {
        engine::CodeRegisters checkRegs{};
        checkRegs.wholeCount = 1;
        checkRegs.wholes[0] = reinterpret_cast<u64>(&pSubmitHandler);
        submittedByHandler =
            (engine::RunCode("DisplayFrame::SubmitCheck", engine::GetVirtual(&pSubmitHandler, kSubmitVirtual_HasPending), checkRegs).whole & 1u) != 0;
    }
    if (submittedByHandler) {
        engine::CodeRegisters subRegs{};
        subRegs.wholeCount = 3;
        subRegs.wholes[0] = reinterpret_cast<u64>(&pSubmitHandler);
        subRegs.wholes[1] = reinterpret_cast<u64>(device.pQueue);
        subRegs.wholes[2] = reinterpret_cast<u64>(&device.lastCommandHandle);
        engine::RunCode("DisplayFrame::Submit", engine::GetVirtual(&pSubmitHandler, kSubmitVirtual_Submit), subRegs);
    } else {
        nn::gfx::Queue::SubmitCommands(device.pQueue, 1, &device.lastCommandHandle);
    }

    nn::gfx::Queue::FenceSync(device.pQueue, device.GetRecordFence(), kFenceAllCommands, 0);
    nn::gfx::Queue::Flush(device.pQueue);

    UpdateWindowFormatForHdr(*pWindow, hdrEnabled == 1 && hdrAllowed != 0, hdrScrgb != 0);

    if (waitsGpuEvent == 1) {
        const s64 sleepSpan = nn::os::ConvertToTimeSpan(nn::os::GetSystemTickFrequency() / 1000);
        while (gfx.EventGetValue(&device.GetRecordEvent()) != 1) nn::os::SleepThread(sleepSpan);
    }

    CallMember0("DisplayFrame::Timestamps", this, kVirtual_ReadGpuTimestamps);
    engine::UnlockMutex(&device.queueMutex);
    engine::SignalEvent(presentDoneEvent);
}

void DisplayFrame::WaitVsync() {
    engine::WaitSystemEvent(vsyncEvent);
    if (vsyncFreeRun != 0 || targetFps >= kMaxClampedFps || targetFps <= 0) return;
    const s64 minTicks = (nn::os::GetSystemTickFrequency() * 9) / (10 * targetFps);
    while (static_cast<s64>(engine::SystemTick()) - frameStartTick < minTicks) engine::WaitSystemEvent(vsyncEvent);
}

void DisplayFrame::EndWaitAndGate() {
    if (IsSuspended()) {
        if (targetFps > 0) {
            const s64 frameTicks = nn::os::GetSystemTickFrequency() / targetFps;
            const s64 rem = (frameStartTick + frameTicks) - static_cast<s64>(engine::SystemTick());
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
    if (pSyncCallback != nullptr) {
        const s64 t0 = static_cast<s64>(engine::SystemTick());
        CallSyncCallback(pSyncCallback, 0);
        callbackTicks += static_cast<s64>(engine::SystemTick()) - t0;
    }

    if (isFenceBeforeAcquire == 1) {
        if (waitIdx != kInvalidWaitIndex) nn::gfx::Sync::Wait(device.GetWaitFence(), kForever);
        gateEndTick = static_cast<s64>(engine::SystemTick());
        if (CanPresentWindow()) {
            gpuTime = gateEndTick - acquireEndTick;
            acquireStartTick = static_cast<s64>(engine::SystemTick());
            nn::gfx::Sync::Wait(pWindow->pAcquireSync, kForever);
            acquireEndTick = static_cast<s64>(engine::SystemTick());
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
        if (pSyncCallback != nullptr) {
            t0 = static_cast<s64>(engine::SystemTick());
            CallSyncCallback(pSyncCallback, 1);
        }
        CallMember0("DisplayFrame::EndGate", this, kVirtual_EndGate);
        if (pSyncCallback != nullptr) callbackTicks += static_cast<s64>(engine::SystemTick()) - t0;
    }

    device.SignalPrimaryEvent();
}

void DisplayFrame::WaitPresentAcquire() {
    engine::WaitEvent(presentDoneEvent);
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

}  // namespace agl
