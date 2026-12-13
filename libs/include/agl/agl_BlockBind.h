#pragma once

#include "agl/agl_DrawContext.h"
#include "nn/gfx/gfx_Buffer.h"

// Blocks, buffers and textures bound at a location word's stages, by the NVN entry points: for the game's objects
namespace agl {

/// Calls bind(stage, slot) for each stage of a location word, in the engine's order
template <typename F>
void ForEachLocationStage(u32 location, F bind) {
    const s32 slot0 = static_cast<s8>(location);
    const s32 slot1 = static_cast<s8>(location >> LocationWord::kSlot1Shift);
    const s32 slot2 = static_cast<s8>(location >> LocationWord::kSlot2Shift);
    const auto mode = static_cast<LocationMode>(location >> LocationWord::kModeShift);
    const auto bindUsed = [&](agl::ShaderStage stage, s32 slot) {
        if (slot != -1) bind(stage, slot);
    };
    switch (mode) {
        case LocationMode::kGraphics:
            bindUsed(agl::ShaderStage::Vertex, slot0);
            bindUsed(agl::ShaderStage::Fragment, slot2);
            bindUsed(agl::ShaderStage::Geometry, slot1);
            break;
        case LocationMode::kMesh:
            bindUsed(agl::ShaderStage::Fragment, slot2);
            bindUsed(agl::ShaderStage::Task, slot0);
            bindUsed(agl::ShaderStage::Mesh, slot1);
            break;
        case LocationMode::kAllStages:
            for (const agl::ShaderStage stage : {agl::ShaderStage::Vertex, agl::ShaderStage::Fragment, agl::ShaderStage::Geometry,
                                                 agl::ShaderStage::Compute, agl::ShaderStage::Task, agl::ShaderStage::Mesh}) {
                bindUsed(stage, slot0);
            }
            break;
        case LocationMode::kCompute:
            bindUsed(agl::ShaderStage::Compute, slot0);
            break;
        case LocationMode::kStage8:
            bindUsed(agl::ShaderStage::Stage8, slot0);
            break;
    }
}

/// A block's GPU address: an element of the current copy
u64 GetBlockAddress(const UniformBlock& block, s32 element);
/// ... of a copy (CurrentCopy: the current one)
constexpr s32 CurrentCopy = -1;
u64 GetBlockCopyAddress(const UniformBlock& block, s32 copy);

/// (false: the location is empty)
bool BindBlockAt(NvnCommandBufferObject* pNvnCommands, const UniformBlock& block, u32 location, u64 address, u64 size);
inline bool BindBlock(NvnCommandBufferObject* pNvnCommands, const UniformBlock& block, u32 location, s32 element) {
    return BindBlockAt(pNvnCommands, block, location, GetBlockAddress(block, element), block.GetSize());
}
void BindUniformRange(NvnCommandBufferObject* pNvnCommands, u32 location, u64 address, u64 size);
void BindStorageRange(NvnCommandBufferObject* pNvnCommands, u32 location, u64 address, u64 size);
/// By the ids of the texture and the sampler; nothing when either is none (false)
bool BindTextureIds(NvnCommandBufferObject* pNvnCommands, u32 location, s32 textureId, u16 samplerId);
struct DrawHolder;
/// The game's: the buffer from its start, the size's low word, bound as a storage buffer at the location's stages of
/// the holder; nothing for size 0
GUEST_REPLACE(agl_storage_buffer_bind) void BindStorageBuffer(DrawHolder& holder, u32 location,
                                                              const nn::gfx::Buffer& buffer, u64 size);
/// The game's: the buffer from its start, the size's low word, bound as a uniform buffer at the location's stages of
/// the holder (the command buffer marked before each); nothing for size 0
GUEST_REPLACE(agl_uniform_buffer_bind) void BindUniformBuffer(DrawHolder& holder, u32 location,
                                                              const nn::gfx::Buffer& buffer, u64 size);
/// The game's: a texture sampler's ids (its +0x68 and +0xf2) bound at the location's stages of the holder
GUEST_REPLACE(agl_texture_ids_bind) bool BindTextureIds(DrawHolder& holder, u32 location, const s32& textureId,
                                                        const s16& samplerId);

}  // namespace agl
