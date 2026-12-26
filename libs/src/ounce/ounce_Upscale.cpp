#include "ounce/ounce_Upscale.h"

#include "host/host_Log.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "ounce/ounce_SettingKeys.h"
#include "renderer.h"

namespace ounce {

namespace {

constexpr const char* kNames[] = {"game", "bilinear", "catmull-rom"};

}  // namespace

Upscaler GetUpscaler() { return static_cast<Upscaler>(static_cast<int>(host::GetSettings().Get(setting::UPSCALER))); }
void SetUpscaler(Upscaler upscaler) {
    if (GetUpscaler() != upscaler) setting_write_int(SET_UPSCALER, static_cast<int>(upscaler));
}
const char* GetUpscalerName(Upscaler upscaler) { return kNames[static_cast<int>(upscaler)]; }

void RecordUpscale(NvnCommandBufferObject* pCommands, const Upscale& upscale) {
    const Upscaler upscaler = GetUpscaler();
    const gpu_upscale_args arguments = {
        upscaler == Upscaler::CatmullRom ? GPU_UPSCALE_CATMULL_ROM : GPU_UPSCALE_BILINEAR,
        upscale.colorId,  upscale.width,       upscale.height,
        upscale.outputId, upscale.outputWidth, upscale.outputHeight,
        upscale.sharpness,
    };
    static bool s_IsLogged;
    if (!s_IsLogged) {
        s_IsLogged = true;
        host::Log("upscale: %s, %ux%u (texture %u) to %ux%u (image %u), the game's parameter %.3f", GetUpscalerName(upscaler), upscale.width, upscale.height, upscale.colorId,
                  upscale.outputWidth, upscale.outputHeight, upscale.outputId, static_cast<double>(upscale.sharpness));
    }
    gpu_upscale(nn::gfx::CommandBuffer(pCommands).GetOpenList(), &arguments);
}

}  // namespace ounce
