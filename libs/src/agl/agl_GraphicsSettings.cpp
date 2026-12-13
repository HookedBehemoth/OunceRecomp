#include "agl/agl_GraphicsSettings.h"

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_ResourceBackend.h"

namespace agl {

namespace {

bool RegisterColor(TextureFormat format, const f32* pColor) {
    return nn::gfx::GetResourceBackend().NvnDeviceRegisterFastClearColor(
        GetGraphicsDevice().pNvnDevice, pColor, engine::pNvnFormats[static_cast<u32>(format)]);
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

}  // namespace agl
