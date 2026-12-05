#include "agl/agl_DisplayFrame.h"

#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Tick.h"

namespace agl {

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

}  // namespace agl
