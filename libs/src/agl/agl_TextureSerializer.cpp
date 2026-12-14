#include "agl/agl_TextureSerializer.h"

#include "agl/agl_ComputeList.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_GPUMemBlock.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_MinMax.h"

namespace agl::utl {

namespace {

constexpr u16 kTarget1DArray = 3;   // NVN's texture target: its layers are its height, which may be 0

}  // namespace

void CopyTextureToBuffer(void* /*pSerializer*/, const GPUMemAddress& memory, const TextureData& texture) {
    RenderManager& rm = GetRenderManager();
    GraphicsDevice& device = GetGraphicsDevice();
    const DynamicTextureShape& shape = texture.shape;
    NvnBufferObject buffer = {};
    nn::gfx::GetResourceBackend().BufferInit(&buffer, device.pGfxDevice, memory.pPool->GetNvnMemoryPool(), static_cast<s64>(memory.offset),
                                             shape.size);
    nn::os::AtomicRef<s32>(rm.copyBufferCount).fetch_add(1);
    nn::gfx::Buffer::FlushMappedRange(&buffer, 0, shape.size);

    nn::gfx::CopyRegion region;
    region.width = nn::util::Max<s32>(shape.width, 1);
    region.height = shape.type == kTarget1DArray ? shape.height : nn::util::Max<s32>(shape.height, 1);
    region.depth = 1;

    DrawHolder holder;
    rm.BeginImmediate(holder);
    const NvnTextureObject* pTexture = rm.GetTexture(texture.textureId).pNvnTexture;
    nn::gfx::CommandBuffer(holder.pCommands)
        .CopyTextureToBuffer(pTexture, nullptr, &region, nn::gfx::Buffer::GetAddress(&buffer), 0);
    if (holder.pCommands == device.pImmediateCommands) device.SignalPrimaryEvent();
    GetDriverQueues().Submit(holder, false, true);
    holder.EndImmediate(nullptr, nullptr, false);

    nn::gfx::Buffer::InvalidateMappedRange(&buffer, 0, shape.size);
    nn::gfx::Buffer::Finalize(&buffer);
    nn::os::AtomicRef<s32>(rm.copyBufferCount).fetch_sub(1);
}

}  // namespace agl::utl
