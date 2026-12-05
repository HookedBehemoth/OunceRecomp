#include "agl/agl_DisplayFrame.h"

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Tick.h"

namespace agl {

namespace {

constexpr u64 kForever = ~0ull;

void CallGuestCallback1(void* pFn, u32 arg) {
    engine::CodeRegisters regs{};
    regs.wholeCount = 1;
    regs.wholes[0] = arg;
    engine::RunCode("DisplayFrame::FrameCallback", pFn, regs);
}

}  // namespace

void GraphicsDevice::BeginPrimaryGate() {
    constexpr u32 kEventWaitEqual = 0;
    constexpr u32 kEventSignalCpu = 0;
    constexpr u32 kCounterTimestamp = 0x10;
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
    cmd.ReportCounter(kCounterTimestamp, counterAddress);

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
    constexpr u32 kEventSignalCpu = 0;
    nn::gfx::GetResourceBackend().EventSignal(&GetRecordEvent(), kEventSignalCpu, 1u);
}

void DisplayFrame::Present() {
    if (presentMode != 2 || pWindow == nullptr || pWindow->isDrawn != 1) return;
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
    const s64 endTick = static_cast<s64>((static_cast<__int128>(endNs) * nn::os::GetSystemTickFrequency()) / 1000000000);
    const s64 elapsed = endTick - frameStartTick;
    deltaTick150 = elapsed;
    maxTick140 = tick148 > elapsed ? tick148 : elapsed;
}

void DisplayFrame::SubmitPresent() {
    if ((state & ~2u) != 0) {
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
        submittedByHandler = (engine::RunCode("DisplayFrame::SubmitCheck", engine::GetVirtual(&pSubmitHandler, 2), checkRegs).whole & 1u) != 0;
    }
    if (submittedByHandler) {
        engine::CodeRegisters subRegs{};
        subRegs.wholeCount = 3;
        subRegs.wholes[0] = reinterpret_cast<u64>(&pSubmitHandler);
        subRegs.wholes[1] = reinterpret_cast<u64>(device.pQueue);
        subRegs.wholes[2] = reinterpret_cast<u64>(&device.lastCommandHandle);
        engine::RunCode("DisplayFrame::Submit", engine::GetVirtual(&pSubmitHandler, 0), subRegs);
    } else {
        gfx.QueueSubmitCommands(device.pQueue, 1, &device.lastCommandHandle);
    }

    gfx.QueueFenceSync(device.pQueue, device.GetRecordFence(), 0, 0);
    gfx.QueueFlush(device.pQueue);

    if (hdrEnabled == 1 && hdrAllowed != 0) {
        if (pWindow->format != BlitWindow::Format_Rgba16f && pWindow->format != BlitWindow::Format_Rgb10a2) {
            pWindow->format = hdrScrgb != 0 ? BlitWindow::Format_Rgba16f : BlitWindow::Format_Rgb10a2;
            pWindow->formatDirty = 1;
        }
    } else if (pWindow->format == BlitWindow::Format_Rgb10a2 || pWindow->format == BlitWindow::Format_Rgba16f) {
        pWindow->format = BlitWindow::Format_Rgba8;
        pWindow->formatDirty = 1;
    }

    if (waitEventFlag == 1) {
        const s64 sleepTicks = nn::os::GetSystemTickFrequency() / 1000;
        const s64 sleepSpan = nn::os::ConvertToTimeSpan(sleepTicks);
        while (gfx.EventGetValue(&device.GetRecordEvent()) != 1) nn::os::SleepThread(sleepSpan);
    }

    engine::CodeRegisters tsRegs{};
    tsRegs.wholeCount = 1;
    tsRegs.wholes[0] = reinterpret_cast<u64>(this);
    engine::RunCode("DisplayFrame::Timestamps", engine::GetVirtual(this, 0x100 / 8), tsRegs);
    engine::UnlockMutex(&device.queueMutex);
    engine::SignalEvent(presentDoneEvent);
}

void DisplayFrame::WaitVsync() {
    engine::WaitSystemEvent(vsyncEvent);
    if (vsyncNoClamp == 0 && targetFps < 60 && targetFps > 0) {
        const s64 minTicks = (nn::os::GetSystemTickFrequency() * 9) / (10 * targetFps);
        while (static_cast<s64>(engine::SystemTick()) - frameStartTick < minTicks) engine::WaitSystemEvent(vsyncEvent);
    }
}

void DisplayFrame::EndWaitAndGate() {
    if ((flags24f & 3u) == 3u) {
        if (targetFps > 0) {
            const s64 frameTicks = nn::os::GetSystemTickFrequency() / targetFps;
            const s64 rem = (frameStartTick + frameTicks) - static_cast<s64>(engine::SystemTick());
            if (rem >= 1) nn::os::SleepThread(nn::os::ConvertToTimeSpan(rem));
        }
        return;
    }

    GraphicsDevice& device = GetGraphicsDevice();
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    if (state == 0 || state == 3) {
        const u32 waitIdx = device.waitIndex;
        if (pFrameCallback != nullptr) {
            const s64 t0 = static_cast<s64>(engine::SystemTick());
            CallGuestCallback1(pFrameCallback, 0);
            tick148 += static_cast<s64>(engine::SystemTick()) - t0;
        }
        if (waitOrderFlag == 1) {
            if (waitIdx != ~0u) gfx.SyncWait(device.GetWaitFence(), kForever);
            gateEndTick = static_cast<s64>(engine::SystemTick());
            if (presentMode == 2 && pWindow->isDrawn == 1) {
                gpuTime = gateEndTick - acquireEndTick;
                acquireStartTick = static_cast<s64>(engine::SystemTick());
                gfx.SyncWait(pWindow->pAcquireSync, kForever);
                acquireEndTick = static_cast<s64>(engine::SystemTick());
            } else {
                WaitVsync();
            }
        } else {
            if (presentMode == 2 && pWindow->isDrawn == 1) gfx.SyncWait(pWindow->pAcquireSync, kForever);
            else WaitVsync();
            if (waitIdx != ~0u) gfx.SyncWait(device.GetWaitFence(), kForever);
            if (waitMode24d != 0xff) {
                waitOrderFlag = 1;
                if (waitMode24d == 2) waitMode24d = 0xff;
            }
        }
        if (waitIdx != ~0u) {
            s64 t0 = 0;
            if (pFrameCallback != nullptr) {
                t0 = static_cast<s64>(engine::SystemTick());
                CallGuestCallback1(pFrameCallback, 1);
            }
            engine::CodeRegisters endRegs{};
            endRegs.wholeCount = 1;
            endRegs.wholes[0] = reinterpret_cast<u64>(this);
            engine::RunCode("DisplayFrame::EndGate", engine::GetVirtual(this, 0x118 / 8), endRegs);
            if (pFrameCallback != nullptr) tick148 += static_cast<s64>(engine::SystemTick()) - t0;
        }
    } else if (vsyncWaitEnabled != 0) {
        WaitVsync();
    }

    device.SignalPrimaryEvent();
}

void DisplayFrame::WaitPresentAcquire() {
    engine::WaitEvent(presentDoneEvent);
    if ((flags24f & 3u) != 3u) {
        if (stateRequest == 0) {
            if (state == 3) state = 1;
            else if (state == 2) state = 0;
        } else if (stateRequest == 2) {
            if ((state & ~2u) == 0) state = 3;
            stateRequest = 0;
        } else if (stateRequest == 1) {
            if ((state | 2u) == 3) state = 2;
            stateRequest = 0;
        } else {
            stateRequest = 0;
        }
    }

    if ((state == 0 || state == 3) && presentMode == 2 && pWindow != nullptr && pWindow->isDrawn == 1) {
        if (waitOrderFlag == 1) {
            if (vsyncNoClamp == 1 && pWindow->numActiveTextures != 2) pWindow->SetNumActiveTextures(2);
        } else if (waitMode24d == 0xff) {
            if (pWindow->numActiveTextures != 2) {
                if (gpuTime >= gpuThresholdLow && (acquireEndTick - acquireStartTick) <= gpuThresholdHigh &&
                    pWindow->texture != 1) {
                    pWindow->SetNumActiveTextures(2);
                }
            } else if (gpuTime > gpuThresholdLow) {
                pWindow->SetNumActiveTextures(3);
            }
        } else {
            if (waitMode24d == 0) {
                if (pWindow->numActiveTextures != 2) pWindow->SetNumActiveTextures(2);
            } else if (waitMode24d == 1) {
                if (pWindow->numActiveTextures != 3) pWindow->SetNumActiveTextures(3);
            }
            pWindow->cropDirty = 0;
            waitMode24d = 0xff;
        }

        if ((flags24f & 3u) != 3u) {
            GraphicsDevice& device = GetGraphicsDevice();
            pWindow->AcquireTexture(device.waitIndex, device.recordIndex, device.ringCount);
        }
    }

    if (pWindow != nullptr) pWindow->ApplyCropIfDirty();
}

}  // namespace agl
