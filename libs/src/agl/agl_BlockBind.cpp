#include "agl/agl_BlockBind.h"

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"

namespace agl {

namespace {

constexpr usize kBindStageSlot = 0x50 / 8;
constexpr s32 kNoTexture = -1;
constexpr u16 kNoSampler = 0xffff;

struct GraphicsDevice {
    u8 reserved000[0x170] = {};
    void* pNvnDevice = nullptr;   // +0x170
};

/// (the word the engine sets before it binds a uniform buffer, see gsys_RenderJob.cpp)
void* Marked(void* pNvnCommands) {
    static_cast<u8*>(pNvnCommands)[0x10] = 1;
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

bool BindBlockAt(void* pNvnCommands, const UniformBlock& block, u32 location, u64 address, u64 size) {
    if (location == LocationWord::kNone) return false;
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    nn::gfx::CommandBuffer markedCmd(Marked(pNvnCommands));
    const engine::Addresses& addresses = engine::GetAddresses();
    void* pCode = engine::GetVirtual(&block, kBindStageSlot);
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        if (pCode == addresses.pBlockBindUniform) {
            markedCmd.SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
        } else if (pCode == addresses.pBlockBindStorage) {
            cmd.SetUnorderedAccessBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
        } else {
            engine::Fatal("a block of an unknown class");
        }
    });
    return true;
}

void BindUniformRange(void* pNvnCommands, u32 location, u64 address, u64 size) {
    if (size == 0) return;
    nn::gfx::CommandBuffer markedCmd(Marked(pNvnCommands));
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        markedCmd.SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
    });
}

void BindStorageRange(void* pNvnCommands, u32 location, u64 address, u64 size) {
    if (size == 0) return;
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        cmd.SetUnorderedAccessBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
    });
}

void BindTextureIds(void* pNvnCommands, u32 location, s32 textureId, u16 samplerId) {
    if (textureId == kNoTexture || samplerId == kNoSampler) return;
    const auto* pGfxDevice = *static_cast<void* const*>(engine::GetAddresses().pGraphicsDevice);
    const auto* pDevice = static_cast<const GraphicsDevice*>(pGfxDevice);
    const u64 handle = nn::gfx::GetTextureHandle(&pDevice->pNvnDevice, textureId, samplerId);
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
        cmd.GetBackend()->BindTexture(pNvnCommands, static_cast<u32>(stage), slot, handle);
    });
}

}  // namespace agl
