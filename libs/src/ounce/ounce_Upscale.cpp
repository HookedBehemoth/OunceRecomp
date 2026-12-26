#include "ounce/ounce_Upscale.h"

#include "host/host_Log.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "ounce/ounce_SettingKeys.h"
#include "vk/vk_Upscale.h"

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
    const vk::Upscale arguments = {
        .filter = upscaler == Upscaler::CatmullRom ? vk::UpscaleFilter::CatmullRom : vk::UpscaleFilter::Bilinear,
        .sourceId = upscale.colorId, .sourceWidth = upscale.width, .sourceHeight = upscale.height,
        .outputId = upscale.outputId, .outputWidth = upscale.outputWidth, .outputHeight = upscale.outputHeight,
    };
    static bool s_IsLogged;
    if (!s_IsLogged) {
        s_IsLogged = true;
        host::Log("upscale: %s, %ux%u (texture %u) to %ux%u (image %u), the game's parameter %.3f", GetUpscalerName(upscaler), upscale.width, upscale.height, upscale.colorId,
                  upscale.outputWidth, upscale.outputHeight, upscale.outputId, static_cast<double>(upscale.sharpness));
    }
    vk::RecordUpscale(nn::gfx::CommandBuffer(pCommands).GetOpenList(), arguments);
}

}  // namespace ounce
