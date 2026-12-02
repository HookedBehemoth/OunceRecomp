#pragma once

#include "agl/agl_DrawContext.h"

// Blocks, buffers and textures bound at a location word's stages, by the NVN entry points: for the game's objects
namespace agl {

/// Calls bind(stage, slot) for each stage of a location word, in the engine's order
template <typename F>
void ForEachLocationStage(u32 location, F bind) {
    const s32 slot0 = static_cast<s8>(location);
    const s32 slot1 = static_cast<s8>(location >> LocationWord::kSlot1Shift);
    const s32 slot2 = static_cast<s8>(location >> LocationWord::kSlot2Shift);
    const auto mode = static_cast<LocationMode>(location >> LocationWord::kModeShift);
    const auto bindUsed = [&](nvn::ShaderStage stage, s32 slot) {
        if (slot != -1) bind(stage, slot);
    };
    switch (mode) {
        case LocationMode::kGraphics:
            bindUsed(nvn::ShaderStage::Vertex, slot0);
            bindUsed(nvn::ShaderStage::Fragment, slot2);
            bindUsed(nvn::ShaderStage::Geometry, slot1);
            break;
        case LocationMode::kMesh:
            bindUsed(nvn::ShaderStage::Fragment, slot2);
            bindUsed(nvn::ShaderStage::Task, slot0);
            bindUsed(nvn::ShaderStage::Mesh, slot1);
            break;
        case LocationMode::kAllStages:
            for (const nvn::ShaderStage stage : {nvn::ShaderStage::Vertex, nvn::ShaderStage::Fragment, nvn::ShaderStage::Geometry,
                                                 nvn::ShaderStage::Compute, nvn::ShaderStage::Task, nvn::ShaderStage::Mesh}) {
                bindUsed(stage, slot0);
            }
            break;
        case LocationMode::kCompute:
            bindUsed(nvn::ShaderStage::Compute, slot0);
            break;
        case LocationMode::kStage8:
            bindUsed(nvn::ShaderStage::Stage8, slot0);
            break;
    }
}

/// A block's GPU address: an element of the current copy
u64 GetBlockAddress(const UniformBlock& block, s32 element);
/// ... of a copy (CurrentCopy: the current one)
constexpr s32 CurrentCopy = -1;
u64 GetBlockCopyAddress(const UniformBlock& block, s32 copy);

/// (false: the location is empty)
bool BindBlockAt(void* pNvnCommands, const UniformBlock& block, u32 location, u64 address, u64 size);
inline bool BindBlock(void* pNvnCommands, const UniformBlock& block, u32 location, s32 element) {
    return BindBlockAt(pNvnCommands, block, location, GetBlockAddress(block, element), block.GetSize());
}
void BindUniformRange(void* pNvnCommands, u32 location, u64 address, u64 size);
void BindStorageRange(void* pNvnCommands, u32 location, u64 address, u64 size);
/// By the ids of the texture and the sampler; nothing when either is none
void BindTextureIds(void* pNvnCommands, u32 location, s32 textureId, u16 samplerId);

}  // namespace agl
