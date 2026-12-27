// The host's upscale (vk_upscale.h).
#include "host/host_Log.h"
#include "vk_upscale.h"
#include "vk/vk_Upscale.h"

#include <atomic>
#include <cstring>

#include "vk_barrier.h"
#include "vk_check.h"
#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_image.h"
#include "vk_pass.h"
#include "vk_passtime.h"
#include "vk_pool.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include <shaders/upscale_spv.h>

namespace vk {

namespace {

using namespace Shader::Backend::SPIRV;   // (the set's layout: kPool*)
static_assert(kPoolSampledBinding + VK_IMAGE_VIEW_TYPE_2D == 1 && kPoolStorageBinding + VK_IMAGE_VIEW_TYPE_2D == 8,
              "upscale.comp's bindings");

VkShaderEXT shader = VK_NULL_HANDLE;
PFN_vkCmdDispatch pDispatch = nullptr;

struct Push {   // (upscale.comp's)
    uint32_t src, dst;
    uint32_t src_size[2], dst_size[2];
    uint32_t kind;
};

/// The colour's writes, by a rendering or a dispatch, and the reads and writes of the output before, ahead of the dispatch
constexpr Dep kBeforeUpscale{VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                                 VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                             VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, 0};

[[noreturn]] void refuse(const char* why, const vk::Upscale& u) {
    host::Fatal("the upscale of %ux%u (texture %u) to %ux%u (image %u) with filter %u cannot be made: %s", u.sourceWidth, u.sourceHeight, u.sourceId,
              u.outputWidth, u.outputHeight, u.outputId, (uint32_t)u.filter, why);
}

}  // namespace

void upscale_device_created() {
    pDispatch = (PFN_vkCmdDispatch)vkGetDeviceProcAddr(dev.device, "vkCmdDispatch");
    VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
    pool_shader_layout(ci);
    ci.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT;
    ci.codeSize = sizeof upscale_spv;
    ci.pCode = upscale_spv;
    ci.pName = "main";
    if (const VkResult r = vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &shader); r != VK_SUCCESS)
        host::Fatal("the upscale shader was not made (VkResult %d)", (int)r);
    object_made(1, "the upscale shader");
}

}  // namespace vk

using namespace vk;

void vk::RecordUpscale(nn::gfx::NativeCommandList* l, const Upscale& u) {
    if (!l->rec || l->secondary) refuse("not in a list that records outside a rendering", u);
    if (u.sourceId >= kPoolNullSlot || u.outputId >= kPoolNullSlot || !u.sourceWidth || !u.sourceHeight || !u.outputWidth || !u.outputHeight)
        refuse("an id or a size out of range", u);
    const VkCommandBuffer cb = pass_dispatch(l, kBeforeUpscale);
    if (const Image* output = pool_image(u.outputId); output && output->own_format) refuse("its output is made without TextureFlags::Image", u);
    const Push push{u.sourceId, u.outputId, {u.sourceWidth, u.sourceHeight}, {u.outputWidth, u.outputHeight}, (uint32_t)u.filter};
    pool_bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
    const VkShaderStageFlagBits st = VK_SHADER_STAGE_COMPUTE_BIT;
    vkCmdBindShadersEXT(cb, 1, &st, &shader);
    pool_push(cb, &push, sizeof push);
    const uint32_t gx = (u.outputWidth + 7) / 8, gy = (u.outputHeight + 7) / 8;
    pDispatch(cb, gx, gy, 1);
    l->after_dispatch = true;
    l->dirty |= List::DIRTY_COMPUTE;
    compute_invalidate(l);   // (the bound compute program and the push data are this dispatch's now)
    draw_push_invalidate(l);
    if (passtime_on()) {
        PassLabel pl;
        pl.what = PT_DISPATCH, pl.kind = l->kind(), pl.w = gx, pl.h = gy, pl.targets = 1;
        pl.prog = 0x7570736361000000ull | (uint32_t)u.filter;   // ("upsca" and the filter: the profile's name for the pass)
        passtime_end(cb, pl);
    }
}
