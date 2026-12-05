#include "agl/agl_DisplayFrame.h"

#include <algorithm>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Event.h"
#include "nn/os/os_Mutex.h"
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

constexpr usize kVirtual_FinishDraw = 0xf8 / 8;
constexpr usize kVirtual_ReadGpuTimestamps = 0x100 / 8;
constexpr usize kVirtual_SetDrawPhase = 0x108 / 8;
constexpr usize kVirtual_EndGate = 0x118 / 8;
constexpr usize kListenerVirtual_BeforeDraw = 0x20 / 8;
constexpr usize kListenerVirtual_AfterTree = 0x28 / 8;
constexpr usize kListenerVirtual_AfterDraw = 0x30 / 8;
constexpr usize kWaiterVirtual_AfterDraw = 0x10 / 8;
constexpr usize kSubmitVirtual_Submit = 0;
constexpr usize kSubmitVirtual_HasPending = 2;

struct FrameRing {
    u8 reserved000[0x498] = {};
    u8 flag498 = 0;     // +0x498
    u8 reserved499[3] = {};
    u32 next = 0;       // +0x49c
    u32 count = 0;      // +0x4a0
    u32 indexA = 0;     // +0x4a4
    u32 indexB = 0;     // +0x4a8
};
static_assert(NN_OFFSETOF(FrameRing, flag498) == 0x498);
static_assert(NN_OFFSETOF(FrameRing, indexB) == 0x4a8);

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
        nn::os::SignalEvent(reinterpret_cast<nn::os::EventType*>(presentDoneEvent));
        return;
    }

    GraphicsDevice& device = GetGraphicsDevice();
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    nn::os::LockMutex(&device.queueMutex);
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
    nn::os::UnlockMutex(&device.queueMutex);
    nn::os::SignalEvent(reinterpret_cast<nn::os::EventType*>(presentDoneEvent));
}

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
    if (pSyncCallback != nullptr) {
        const s64 t0 = nn::os::GetSystemTick();
        CallSyncCallback(pSyncCallback, 0);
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
        if (pSyncCallback != nullptr) {
            t0 = nn::os::GetSystemTick();
            CallSyncCallback(pSyncCallback, 1);
        }
        CallMember0("DisplayFrame::EndGate", this, kVirtual_EndGate);
        if (pSyncCallback != nullptr) callbackTicks += nn::os::GetSystemTick() - t0;
    }

    device.SignalPrimaryEvent();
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
    if (pDrawBoundaryCallback != nullptr) CallSyncCallback(reinterpret_cast<void*>(pDrawBoundaryCallback), 1);
    isPresented = 0;
    {
        DrawHolder holder;
        GraphicsDevice& device = GetGraphicsDevice();
        device.isRecording = 1;
        device.BeginPrimaryGate();
        if (pListener != nullptr) {
            engine::CodeRegisters regs{};
            regs.wholeCount = 2;
            regs.wholes[0] = reinterpret_cast<u64>(pListener);
            regs.wholes[1] = reinterpret_cast<u64>(&holder);
            engine::RunCode("DisplayFrame::ListenerBeforeDraw", engine::GetVirtual(pListener, kListenerVirtual_BeforeDraw), regs);
            engine::CodeRegisters phaseRegs{};
            phaseRegs.wholeCount = 2;
            phaseRegs.wholes[0] = reinterpret_cast<u64>(this);
            phaseRegs.wholes[1] = 3;
            engine::RunCode("DisplayFrame::SetDrawPhase", engine::GetVirtual(this, kVirtual_SetDrawPhase), phaseRegs);
        }

        const engine::Addresses& addresses = engine::GetAddresses();
        auto** ppTag = static_cast<void**>(addresses.pDrawTreeTag);
        if (*ppTag == nullptr) *ppTag = addresses.pDrawTreeTagValue;
        engine::CodeRegisters treeRegs{};
        treeRegs.wholeCount = 2;
        treeRegs.wholes[0] = reinterpret_cast<u64>(pDrawTree);
        treeRegs.wholes[1] = reinterpret_cast<u64>(ppTag);
        u8* pRoot = reinterpret_cast<u8*>(
            engine::RunCode("DisplayFrame::DrawTreeRoot", engine::GetVirtual(pDrawTree, 0), treeRegs).whole);
        void* pTreeMutex = *reinterpret_cast<void* const*>(pRoot + 0x248);
        if (pTreeMutex != nullptr) nn::os::LockMutex(static_cast<nn::os::MutexType*>(pTreeMutex));
        engine::GetCalls().sead_method_tree_call(pRoot + 0x1d8);
        if (pTreeMutex != nullptr) nn::os::UnlockMutex(static_cast<nn::os::MutexType*>(pTreeMutex));

        if (pListener != nullptr) {
            engine::CodeRegisters regs{};
            regs.wholeCount = 2;
            regs.wholes[0] = reinterpret_cast<u64>(pListener);
            regs.wholes[1] = reinterpret_cast<u64>(&holder);
            engine::RunCode("DisplayFrame::ListenerAfterTree", engine::GetVirtual(pListener, kListenerVirtual_AfterTree), regs);
        }
        if (void* pTarget = pAfterDraw != nullptr ? pAfterDraw : pListener; pTarget != nullptr) {
            engine::CodeRegisters regs{};
            regs.wholeCount = 3;
            regs.wholes[0] = reinterpret_cast<u64>(pTarget);
            regs.wholes[1] = reinterpret_cast<u64>(&holder);
            regs.wholes[2] = reinterpret_cast<u64>(pWindow);
            engine::RunCode("DisplayFrame::AfterDraw", engine::GetVirtual(pTarget, kListenerVirtual_AfterDraw), regs);
        }

        const u64 counterAddr = nn::gfx::Buffer::GetAddress(device.GetRecordCounterBuffer());
        nn::gfx::CommandBuffer cmd(device.pImmediateCommands);
        cmd.ReportCounter(static_cast<u32>(nn::gfx::CounterType::Timestamp), counterAddr + 0x10);
        device.lastCommandHandle = cmd.EndRecording();
        device.maxCommandUsed = std::max(device.maxCommandUsed, cmd.GetCommandMemoryUsed());
        device.maxControlUsed = std::max(device.maxControlUsed, cmd.GetControlMemoryUsed());
        device.isRecording = 0;

        if ((waitsGpuEvent & 1) == 0) CallMember0("DisplayFrame::FinishDraw", this, kVirtual_FinishDraw);
    }

    if (waitsGpuEvent == 1) {
        engine::CodeRegisters regs{};
        regs.wholeCount = 3;
        regs.wholes[0] = reinterpret_cast<u64>(pDrawWaiter);
        regs.wholes[1] = 1;
        regs.wholes[2] = 0;
        engine::RunCode("DisplayFrame::DrawWaiter", engine::GetVirtual(pDrawWaiter, kWaiterVirtual_AfterDraw), regs);
    }

    if (auto* pRing = *static_cast<FrameRing* const*>(engine::GetAddresses().ppFrameRing); pRing != nullptr) {
        u32 prev = pRing->indexB;
        pRing->indexA = prev;
        pRing->indexB = pRing->next;
        if (prev + pRing->count < prev) {
            prev %= pRing->count;
            pRing->indexA = prev;
            pRing->next = prev;
        }
        pRing->flag498 = 0;
    }

    if (pDrawBoundaryCallback != nullptr) CallSyncCallback(reinterpret_cast<void*>(pDrawBoundaryCallback), 0);
}

}  // namespace agl
