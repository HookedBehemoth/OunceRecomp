#include "game/game_MovieRenderer.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"

namespace game {

namespace {

constexpr u32 kMemoryAlignment = 0x2000;
constexpr u32 kMemoryKind = 2;
constexpr usize kVtableHeader = 0x10;   // (a vtable symbol's address to its first function)

/// A plane's texture: of the frame's size (the chroma plane's half of it), a frame's
agl::DynamicTexture& AllocatePlane(agl::DrawHolder& holder, agl::TextureFormat format, u32 width, u32 height,
                                   engine::TexturePlace place) {
    agl::DynamicTextureDesc desc;
    desc.pName = "MovieRenderer";
    desc.format = format;
    desc.width = width;
    desc.height = height;
    desc.flags = agl::DynamicTextureDescFlag::Unk2;
    return agl::record::AllocateTexture(holder, desc, place);
}

void CopyPlane(agl::DrawHolder& holder, const NvnBufferObject& buffer, const agl::DynamicTexture& texture,
               const nn::gfx::CopyRegion& region) {
    const NvnTextureObject* pTexture = agl::GetRenderManager().GetTexture(texture.textureId).pNvnTexture;
    nn::gfx::CommandBuffer(holder.pCommands)
        .CopyBufferToTexture(nn::gfx::Buffer::GetAddress(&buffer), pTexture, nullptr, &region, 0);
}

}  // namespace

void MovieRenderer::Init(f32 newValue, void* pHeap, void* pNewOwner, u32 newWidth, u32 newHeight) {
    pOwner = pNewOwner;
    width = newWidth;
    height = newHeight;
    value = newValue;
    const u64 lumaSize = static_cast<u64>(newHeight * newWidth);
    const u64 chromaSize = static_cast<u64>((newHeight >> 1) * (newWidth & ~1u));
    const nn::gfx::Device* pDevice = agl::GetGraphicsDevice().pGfxDevice;
    for (s32 i = 0; i < CopyCount; i++) {
        agl::GPUMemBlockDesc desc;
        desc.size = lumaSize + chromaSize;
        desc.pHeap = pHeap;
        desc.alignment = kMemoryAlignment;
        desc.kind = kMemoryKind;
        desc.pName = "Unknown";
        agl::AllocGPUMemBlockOfKind(memory[i], desc, 1);
        NvnMemoryPoolObject* pPool = memory[i].GetMemoryPool()->GetNvnMemoryPool();
        nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
        gfx.BufferInit(&lumaBuffers[i], pDevice, pPool, 0, lumaSize);
        gfx.BufferInit(&chromaBuffers[i], pDevice, pPool, static_cast<s64>(lumaSize), chromaSize);
    }
}

void MovieRenderer::Finalize() {
    unk190 = 0;
    for (s32 i = 0; i < CopyCount; i++) {
        nn::gfx::Buffer::Finalize(&lumaBuffers[i]);
        nn::gfx::Buffer::Finalize(&chromaBuffers[i]);
        memory[i].Release();
    }
}

void MovieRenderer::Destruct() {
    unk190 = 0;
    pVtable = engine::pMovieRendererVtable;
    for (s32 i = 0; i < CopyCount; i++) {
        nn::gfx::Buffer::Finalize(&lumaBuffers[i]);
        nn::gfx::Buffer::Finalize(&chromaBuffers[i]);
        memory[i].Release();
    }
    for (s32 i = CopyCount - 1; i >= 0; i--) {
        *reinterpret_cast<void**>(&memory[i]) = engine::pGpuMemBlockVtable + kVtableHeader;
        memory[i].Destruct();
    }
    nn::os::FinalizeMutex(&mutex);
}

void MovieRenderer::CopyFrame(agl::DrawHolder& holder, u32 param0, u32 param1) {
    agl::DynamicTexture& luma =
        AllocatePlane(holder, agl::TextureFormat::R8_Unorm, width, height, engine::TexturePlace::MovieLuma);
    agl::DynamicTexture& chroma =
        AllocatePlane(holder, agl::TextureFormat::R8_G8_Unorm, width >> 1, height >> 1, engine::TexturePlace::MovieChroma);
    nn::gfx::CopyRegion region;
    region.width = static_cast<s32>(width);
    region.height = static_cast<s32>(height);
    region.depth = 1;
    CopyPlane(holder, GetBuffer(lumaBuffers), luma, region);
    region.width = static_cast<s32>(width >> 1);
    region.height = static_cast<s32>(height >> 1);
    CopyPlane(holder, GetBuffer(chromaBuffers), chroma, region);
    Draw(holder, &luma, &chroma, param0, param1);
    agl::DynamicTexture* pLuma = &luma;
    agl::DynamicTexture* pChroma = &chroma;
    agl::record::FreeTexture(pLuma);
    agl::record::FreeTexture(pChroma);
}

}  // namespace game
