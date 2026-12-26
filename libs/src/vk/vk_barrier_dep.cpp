// NVN's barriers as Vulkan memory dependencies (vk_barrier.h has the table): the bits' translation, pure (no loaded
// Vulkan function: hr links it too). vk_barrier.cpp records them.
#include "vk_barrier.h"

#include "nn/gfx/gfx_Enum.h"

namespace hsd {
namespace {

constexpr VkPipelineStageFlags2 kGraphics = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;
constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
constexpr VkPipelineStageFlags2 kCopies = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
constexpr VkPipelineStageFlags2 kFragments = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                                             VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

constexpr VkAccessFlags2 kAttachmentWrites = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
constexpr VkAccessFlags2 kAttachments = kAttachmentWrites | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
constexpr VkAccessFlags2 kStorageWrite = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
constexpr VkAccessFlags2 kTransfers = VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
// Explicit GPU data accesses (instead of MEMORY_READ|WRITE, which forces RADV to invalidate SQI/SQK instruction caches).
constexpr VkAccessFlags2 kDataAccess = kAttachments | kTransfers |
                                       VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT |
                                       VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT |
                                       VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;

}  // namespace

const Dep kAfterDispatch{kCompute, kGraphics | kCopies, kStorageWrite, kDataAccess, 0};
const Dep kBeforeTransfer{kFragments, kCopies | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, kAttachmentWrites | kStorageWrite,
                          kTransfers | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, 0};
const Dep kBeforeBufferClear{kGraphics, kCopies, kStorageWrite, VK_ACCESS_2_TRANSFER_WRITE_BIT, 0};
const Dep kAfterTransfer{kCopies, kGraphics | kCompute | kCopies, VK_ACCESS_2_TRANSFER_WRITE_BIT, kDataAccess, 0};
const Dep kAfterClearDraw{VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, kGraphics | kCompute | kCopies, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                          kDataAccess, 0};

Dep nvn_barrier_dep(int32_t bits) {
    Dep d;
    if (bits & nn::gfx::BarrierBit_OrderPrimitives) {
        d.src |= kGraphics | kCompute, d.dst |= kGraphics | kCompute | kCopies;
        d.src_access |= kAttachmentWrites | kStorageWrite;
        d.dst_access |= kAttachments | kStorageWrite | kTransfers | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT;
    }
    if (bits & (nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_OrderFragmentsTiled)) {
        d.src |= kFragments, d.dst |= kFragments | kCompute | kCopies;
        d.src_access |= kAttachmentWrites | kStorageWrite;
        d.dst_access |= kAttachments | kStorageWrite | kTransfers;
    }
    if (bits & nn::gfx::BarrierBit_OrderIndirectData) {
        d.src |= kGraphics | kCompute, d.dst |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
        d.src_access |= kAttachmentWrites | kStorageWrite;
        d.dst_access |= VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
    }
    if (d.empty()) return d;
    VkAccessFlags2 reads = 0;
    if (bits & nn::gfx::BarrierBit_InvalidateTexture) reads |= VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    if (bits & nn::gfx::BarrierBit_InvalidateShader)
        reads |= VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    if (reads && !(d.dst & (kGraphics | kCompute) & ~VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT)) d.dst |= kGraphics | kCompute;
    d.dst_access |= reads;
    // (by region: the tiled order alone)
    if ((bits & (nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_OrderIndirectData)) == 0)
        d.flags = VK_DEPENDENCY_BY_REGION_BIT;
    return d;
}

}  // namespace hsd
