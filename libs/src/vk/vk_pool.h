// NVN's texture and sampler pools as one descriptor set (descriptor indexing, update after bind), the game's texture and
// sampler ids as array indexes. Per Vulkan view type a binding of kPoolSlots sampled images and one of storage images, then
// the sampler pool twice, plain and depth compare (the translator's emit_spirv.h kPool*). A registration
// (nvnTexturePoolRegisterTexture / RegisterSampler, on the game's thread) writes the entries of every view type the
// texture's target allows, from views cached on its image, and the samplers from a cache by their create info; one that
// holds what the id already holds writes nothing. Every other entry is null (robustness2's null descriptors); slot
// kPoolNullSlot always is, and the shaders clamp image ids to it. An image that goes takes its entries with it (nulled).
// Uniform and storage buffers are read by device address: the set holds images and samplers only. Beside each texture id
// its answer byte (the translator's texture type and integer bit), for the draws' texture checks.
//
// Also the device functions the draws call.
#pragma once

#include <cstdint>
#include <vector>

#include "nn/gfx/gfx_SamplerState.h"
#include "vk_internal.h"

namespace hsd {

#define GPU_VK_M2B(X)                                                                                                  \
    X(vkCreateShadersEXT) X(vkDestroyShaderEXT) X(vkCmdBindShadersEXT) X(vkCmdSetVertexInputEXT)                       \
    X(vkCmdSetViewportWithCount) X(vkCmdSetScissorWithCount) X(vkCmdSetBlendConstants) X(vkCmdSetStencilReference)    \
    X(vkCmdSetStencilCompareMask) X(vkCmdSetStencilWriteMask) X(vkCmdSetDepthBias) X(vkCmdSetDepthBiasEnable)          \
    X(vkCmdSetLineWidth) X(vkCmdSetDepthBoundsTestEnable) X(vkCmdSetCullMode) X(vkCmdSetFrontFace)                     \
    X(vkCmdSetPrimitiveTopology) X(vkCmdSetPrimitiveRestartEnable) X(vkCmdSetDepthTestEnable)                          \
    X(vkCmdSetDepthWriteEnable) X(vkCmdSetDepthCompareOp) X(vkCmdSetStencilTestEnable) X(vkCmdSetStencilOp)            \
    X(vkCmdSetRasterizerDiscardEnable) X(vkCmdSetPolygonModeEXT) X(vkCmdSetDepthClampEnableEXT)                        \
    X(vkCmdSetDepthClipEnableEXT)                                                                                      \
    X(vkCmdSetAlphaToCoverageEnableEXT) X(vkCmdSetColorBlendEnableEXT) X(vkCmdSetColorBlendEquationEXT)                \
    X(vkCmdSetColorWriteMaskEXT) X(vkCmdSetRasterizationSamplesEXT) X(vkCmdSetSampleMaskEXT)                           \
    X(vkCmdSetProvokingVertexModeEXT)                                                                                  \
    X(vkCmdBindVertexBuffers2) X(vkCmdBindIndexBuffer) X(vkCmdDraw) X(vkCmdDrawIndexed)                                \
    X(vkCreateDescriptorSetLayout) X(vkCreatePipelineLayout) X(vkCreateDescriptorPool) X(vkAllocateDescriptorSets)     \
    X(vkUpdateDescriptorSets) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) X(vkCreateSampler)                      \
    X(vkBindBufferMemory) X(vkMapMemory)                                                                               \
    X(vkCmdDrawIndirect) X(vkCmdDrawIndexedIndirect) X(vkCmdDrawIndirectCount) X(vkCmdDrawIndexedIndirectCount)        \
    X(vkCmdDrawMeshTasksEXT) X(vkCmdDrawMeshTasksIndirectEXT) X(vkCmdDrawMeshTasksIndirectCountEXT)
#define GPU_VK_DECLARE(f) extern PFN_##f f;
namespace vkfn {
GPU_VK_M2B(GPU_VK_DECLARE)
}
#undef GPU_VK_DECLARE

/// What differs between the GPUs the game runs on (vk_needs.inc has what all of them have); set before the device is made
struct DrawCaps {
    VkShaderStageFlags sg32_stages = 0;   // (stages the GPU runs at 32 lanes when asked: the translator's profile follows)
    uint32_t subgroup_size = 64, subgroup_max = 64;
    VkDriverId driver_id{};
    bool mesh_queries = false;   // (mesh shader invocations counted, for debug.pstats only)
};
extern DrawCaps caps;
constexpr uint32_t kMaxPush = 256;   // (bytes of push constants)

/// (after vkCreateDevice) the functions, the pools' set, the window table
void draw_device_created();

// ---- the pools' set ----
/// The set bound on a command buffer at a bind point (before its first draw or dispatch there)
void pool_bind(VkCommandBuffer cb, VkPipelineBindPoint point);
void pool_push(VkCommandBuffer cb, const void* data, uint32_t bytes);
/// A shader object's layout: the set and the push constant range every shader object shares
void pool_shader_layout(VkShaderCreateInfoEXT& ci);

/// (the host's registrations, any thread)
void pool_texture_registered(int id, const vk::Texture* t, const vk::TextureView* v);
void pool_sampler_registered(int id, const nn::gfx::SamplerState* p);
/// (each present, the Presentation Thread) the user's texture filtering: when anisotropic_filtering or texture_lod_bias
/// changed, mip-mapped samplers get at least that anisotropy and the bias added, and every registered id is written again
void pool_samplers_present();
struct Image;
/// (vk_image.cpp, an image destroyed once the GPU is done with it) the entries that hold it nulled
void pool_image_gone(const Image* im);
/// The answer byte of texture id: the translator's texture type | 0x80 for an integer format (0xFF: none registered)
uint8_t pool_answer(uint32_t id);
/// (logs) what texture id's entries hold
void pool_describe(uint32_t id, char* out, size_t cap);
/// (debug.dlist) a texture id in one short phrase: its size, NVN format and levels, and the prepared asset's name or how
/// its image was written ("-": not registered)
void pool_brief(uint32_t id, char* out, size_t cap);
/// (logs) what sampler id was registered with
void pool_sampler_describe(uint32_t id, char* out, size_t cap);
/// (debug.phlog) id is registered for a texture whose image is gone (locked)
bool pool_no_image(uint32_t id);
/// (debug.texdump) the image texture id's entries hold (null: none), locked; the caller keeps it alive (a draw binds it)
const Image* pool_image(uint32_t id);

/// (the transient pool) 1: id names an image in the pool that is not its range's owner (another target took its memory:
/// its content is that target's); the ids that do, for the 600-present block
int pool_stale(uint32_t id);
void pool_stale_census(char* out, size_t cap);

void pool_stats(char* out, size_t cap);

}  // namespace hsd
