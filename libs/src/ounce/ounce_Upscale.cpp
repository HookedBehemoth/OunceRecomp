#include "ounce/ounce_Upscale.h"

#include <cstdint>

#include "hos.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "renderer.h"
#include "ounce/ounce_Settings.h"

static_assert(HOS_UPSCALER_GAME == 0 && HOS_UPSCALER_BILINEAR == 1 && HOS_UPSCALER_CATMULL_ROM == 2,
              "the upscaler setting's choices");

namespace {

const char* const kNames[HOS_UPSCALER_KINDS] = {"game", "bilinear", "catmull-rom", "fsr3", "xess", "dlss"};

struct NdsrBlock {
    uint64_t unk00;
    uint32_t in_w, in_h;
    uint64_t unk10;
    uint32_t out_w, out_h;
    uint64_t unk20;
    uint64_t src_tex;
    uint32_t src_id, pad0;
    uint64_t dst_tex;
    uint32_t dst_id, pad1;
    float param_a, param_c;
};

}  // namespace

extern "C" {

const char* hos_upscaler_name(hos_upscaler kind) {
    return static_cast<unsigned>(kind) < HOS_UPSCALER_KINDS ? kNames[kind] : "?";
}

int hos_upscaler_set(hos_upscaler kind) {
    if (kind != HOS_UPSCALER_GAME && kind != HOS_UPSCALER_BILINEAR && kind != HOS_UPSCALER_CATMULL_ROM) return 0;
    if (hos_upscaler_get() != kind) setting_write_int(SET_UPSCALER, kind);
    return 1;
}

hos_upscaler hos_upscaler_get(void) { return static_cast<hos_upscaler>(setting_int(SET_UPSCALER)); }

int hos_upscaler_allows(hos_upscaler kind, float scale) {
    return kind == HOS_UPSCALER_BILINEAR || kind == HOS_UPSCALER_CATMULL_ROM ||
           (kind == HOS_UPSCALER_GAME && scale <= 1.0f);
}

void hos_upscale_record(const hos_upscale* u) {
    const hos_upscaler k = hos_upscaler_get();
    const gpu_upscale_args a = {
        k == HOS_UPSCALER_CATMULL_ROM ? GPU_UPSCALE_CATMULL_ROM : GPU_UPSCALE_BILINEAR,
        u->src_id, u->src_w, u->src_h, u->dst_id, u->dst_w, u->dst_h, u->sharpness,
    };
    static int told = 0;
    if (!told) {
        told = 1;
        hos_log("upscale: %s, %ux%u (texture %u) to %ux%u (image %u), the game's parameter %.3f",
                kNames[k], u->src_w, u->src_h, u->src_id, u->dst_w, u->dst_h, u->dst_id, u->sharpness);
    }
    gpu_upscale(nn::gfx::CommandBuffer(reinterpret_cast<NvnCommandBufferObject*>(u->cmd)).GetOpenList(), &a);
}

}  // extern "C"

namespace ounce {

void UpscaleFromBlock(void* pCommands, const void* pBlock) {
    const auto* b = static_cast<const NdsrBlock*>(pBlock);
    const hos_upscale u = {
        reinterpret_cast<uint64_t>(pCommands),
        b->src_id, b->in_w, b->in_h,
        b->dst_id, b->out_w, b->out_h,
        b->param_a,
    };
    hos_upscale_record(&u);
}

}  // namespace ounce
