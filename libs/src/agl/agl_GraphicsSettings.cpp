#include "agl/agl_GraphicsSettings.h"

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_Memory.h"

namespace agl {

namespace {

bool RegisterColor(TextureFormat format, const f32* pColor) {
    return nn::gfx::GetResourceBackend().NvnDeviceRegisterFastClearColor(
        GetGraphicsDevice().pNvnDevice, pColor,
        static_cast<nn::gfx::NvnFormat>(engine::pNvnFormats[static_cast<u32>(format)]));
}

}  // namespace

GraphicsSettings& GetGraphicsSettings() { return *static_cast<GraphicsSettings*>(hr_pRecordOptions); }

bool GraphicsSettings::RegisterFastClearColor(TextureFormat format, const f32* pColor) const {
    return RegisterColor(format, pColor);
}

void GraphicsSettings::SetUpForTextureAllocator() {
    constexpr f32 kBlack[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    constexpr u32 kCpuUncachedAttributes = 0x8f3;
    constexpr u32 kGpuUncachedAttributes = 0xa51;
    RegisterColor(TextureFormat::R16_G16_B16_A16_Float, kBlack);
    flags |= Flag_MemoryCallback;
    cpuUncachedAttributes = kCpuUncachedAttributes;
    gpuUncachedAttributes = kGpuUncachedAttributes;
}

void QueueMemorySettings::SetDefaults() {
    nn::util::FillMemory(this, 0, NN_OFFSETOF(QueueMemorySettings, makesQueue));
    overlapChoice = OverlapChoice::Off;
    dlBuffer.copyCount = 2;
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    NvnDeviceObject* const pNvnDevice = GetGraphicsDevice().pNvnDevice;
    auto getInteger = [&](nn::gfx::DeviceInfo info) {
        s32 value;
        gfx.NvnDeviceGetInteger(pNvnDevice, static_cast<u32>(info), &value);
        return static_cast<s64>(value);
    };
    const s64 compute = getInteger(nn::gfx::DeviceInfo::QueueComputeMemoryDefaultSize);
    const s64 command = getInteger(nn::gfx::DeviceInfo::QueueCommandMemoryMinSize);
    const s64 control = getInteger(nn::gfx::DeviceInfo::QueueControlMemoryMinSize);
    for (s32 i = 1; i < QueueCount; ++i) {
        if (i <= 3) queues[i].computeMemorySize = compute;
        queues[i].commandMemorySize = command;
        queues[i].controlMemorySize = control;
    }
    constexpr u8 kMade[QueueCount] = {0, 1, 0, 1, 1, 1};
    for (s32 i = 0; i < QueueCount; ++i) makesQueue[i] = kMade[i];
    dlBuffer.commandSize = 0x20000;
    dlBuffer.controlSize = 0x10000;
    dlBuffer.listCount = 0x18;
    dlBuffer.entryCount = 0xc;
}

}  // namespace agl
