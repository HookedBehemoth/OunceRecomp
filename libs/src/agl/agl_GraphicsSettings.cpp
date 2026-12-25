#include "agl/agl_GraphicsSettings.h"

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Memory.h"

namespace agl {

GraphicsSettings& GetGraphicsSettings() { return *agl::s_pGraphicsSettings; }

// (the renderer has no colours of a fast clear: none is registered, and the game clears as ever)
bool GraphicsSettings::RegisterFastClearColor(TextureFormat, const f32*) const { return false; }   // (f_80b64b90)

void GraphicsSettings::SetUpForTextureAllocator() {
    constexpr u32 kCpuUncachedAttributes = 0x8f3;
    constexpr u32 kGpuUncachedAttributes = 0xa51;
    // (the game registers black as a fast clear here)
    cpuUncachedAttributes = kCpuUncachedAttributes;
    gpuUncachedAttributes = kGpuUncachedAttributes;
}

void QueueMemorySettings::SetDefaults() {
    nn::util::FillMemory(this, 0, NN_OFFSETOF(QueueMemorySettings, makesQueue));
    overlapChoice = OverlapChoice::Off;
    dlBuffer.copyCount = 2;
    constexpr u8 kMade[QueueCount] = {0, 1, 0, 1, 1, 1};
    for (s32 i = 0; i < QueueCount; ++i) makesQueue[i] = kMade[i];
    dlBuffer.listCount = 0x18;
}

}  // namespace agl
