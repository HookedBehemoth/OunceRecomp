#include "agl/agl_BlockBind.h"

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_Texture.h"

namespace agl {

namespace {

constexpr s32 kNoTexture = -1;
constexpr u16 kNoSampler = 0xffff;

/// (the word the engine sets before it binds a uniform buffer, see gsys_RenderJob.cpp)
NvnCommandBufferObject* Marked(NvnCommandBufferObject* pNvnCommands) {
    pNvnCommands->reserved[0x10] = 1;
    return pNvnCommands;
}

}  // namespace

u64 GetBlockAddress(const UniformBlock& block, s32 element) {
    const u32 index = block.GetElementCount() * block.GetCurrentCopy() + static_cast<u32>(element);
    return block.GetBaseAddress() + static_cast<u64>(block.GetAlignedSize()) * static_cast<s64>(static_cast<s32>(index));
}

u64 GetBlockCopyAddress(const UniformBlock& block, s32 copy) {
    const s32 count = static_cast<s32>(block.GetCopyCount());
    u32 index = block.GetCurrentCopy();
    if (copy != CurrentCopy) index = static_cast<u32>(count != 0 ? copy % count : copy);
    return block.GetBaseAddress() + static_cast<u64>(block.GetAlignedSize()) * (block.GetElementCount() * index);
}

bool BindBlockAt(NvnCommandBufferObject* pNvnCommands, const UniformBlock& block, u32 location, u64 address, u64 size) {
    if (location == LocationWord::kNone) return false;
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    nn::gfx::CommandBuffer markedCmd(Marked(pNvnCommands));
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        if (block.HasUniformBind()) {
            markedCmd.SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
        } else if (static_cast<const ShaderStorageBlock&>(block).HasStorageBind()) {
            cmd.SetUnorderedAccessBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
        } else {
            engine::Fatal("a block of an unknown class");   // DEVIATION(engine-classes-known-only)
        }
    });
    return true;
}

void BindUniformRange(NvnCommandBufferObject* pNvnCommands, u32 location, u64 address, u64 size) {
    if (size == 0) return;
    nn::gfx::CommandBuffer markedCmd(Marked(pNvnCommands));
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        markedCmd.SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
    });
}

void BindStorageRange(NvnCommandBufferObject* pNvnCommands, u32 location, u64 address, u64 size) {
    if (size == 0) return;
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        cmd.SetUnorderedAccessBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
    });
}

bool BindTextureIds(NvnCommandBufferObject* pNvnCommands, u32 location, s32 textureId, u16 samplerId) {
    if (textureId == kNoTexture || samplerId == kNoSampler) return false;
    const u64 handle = nn::gfx::GetTextureHandle(nn::gfx::AsDevice(&GetGraphicsDevice().pNvnDevice), textureId, samplerId);
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        cmd.GetBackend()->BindTexture(pNvnCommands, static_cast<u32>(stage), slot, handle);
    });
    return true;
}

void BindStorageBuffer(DrawHolder& holder, u32 location, const nn::gfx::Buffer& buffer, u64 size) {
    if (size == 0) return;
    const u64 address = buffer.GetGpuAddress();
    // (the game binds the size's low word)
    const u32 boundSize = static_cast<u32>(size);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        cmd.SetUnorderedAccessBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), boundSize);
    });
}

void BindUniformBuffer(DrawHolder& holder, u32 location, const nn::gfx::Buffer& buffer, u64 size) {
    if (size == 0) return;
    const u64 address = buffer.GetGpuAddress();
    // (the game binds the size's low word)
    const u32 boundSize = static_cast<u32>(size);
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        nn::gfx::CommandBuffer(Marked(holder.pCommands))
            .SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), boundSize);
    });
}

bool BindTextureIds(DrawHolder& holder, u32 location, const s32& textureId, const s16& samplerId) {
    return BindTextureIds(holder.pCommands, location, textureId, static_cast<u16>(samplerId));
}

}  // namespace agl
