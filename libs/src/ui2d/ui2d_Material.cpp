#include "ui2d/ui2d_Material.h"

#include <bit>
#include <cstring>
#include <iterator>

#include "nvn/nvn_Procs.h"
#include "ui2d/ui2d_DrawState.h"
#include "ui2d/ui2d_Effects.h"

namespace ui2d {

namespace {

using nn::gfx::ShaderStage_Pixel;
using nn::gfx::ShaderStage_Vertex;

constexpr u32 kAllStages = 0x1ff;

// (the texture units that the shaders' samplers have; there is none for a seventh texture: the game binds one at the number
// its register holds by chance, and no material seen has seven)
constexpr s32 kTextureUnits[] = {8, 9, 10, 13, 14, 15};

}  // namespace

void ShaderProgram::Bind(nn::gfx::CommandBuffer& commands) const {
    const ShaderProgramEntry* pEntry = nullptr;
    if ((flags & ShaderVariation::Flag_HasSource) != 0) {
        pEntry = pVariation->pSource;
    } else if ((flags & ShaderVariation::Flag_HasBinary) != 0) {
        pEntry = pVariation->pBinary;
    } else if ((flags & ShaderVariation::Flag_HasIntermediate) != 0) {
        pEntry = pVariation->pIntermediate;
    } else {
        return;
    }
    commands.SetShader(pEntry->pShader, kAllStages);
}

u16 ShaderParams::GetBlockSize() const {
    if (pResource->uniformBlockIndex >= 0) return pResource->pUniformBlocks[pResource->uniformBlockIndex].size;
    if (pResource->storageBlockIndex >= 0) return pResource->pStorageBlocks[pResource->storageBlockIndex].size;
    return 0;
}

void ShaderParams::SpreadChanges() {
    if ((changedFlags & ChangedFlag_Any) == 0) return;
    if (bufferCount > 1 && unk70 > 0) {
        for (s32 word = 0; word < changedWordCount; ++word) {
            for (s32 buffer = 0; buffer < bufferCount; ++buffer) pBufferChanged[word + changedWordCount * buffer] |= pChanged[word];
            pChanged[word] = 0;
        }
    }
    outOfDate = 0xff;
    changedFlags = static_cast<u8>(changedFlags & ~ChangedFlag_Any);
}

void ShaderParams::Update(s32 bufferIndex) {
    if (bufferSize == 0) return;
    SpreadChanges();
    const u32 bufferBit = 1u << (bufferIndex & 0x1f);
    if ((bufferBit & outOfDate) == 0) return;
    const nn::gfx::Buffer& buffer = pBuffers[bufferIndex];
    auto* pBlock = static_cast<u8*>(nvn::GetProcs().BufferMap(buffer.GetHandle()));
    u32* pBufferWords = pBufferChanged + changedWordCount * bufferIndex;
    const s32 wordCount = (pResource->optionCount + OptionsInWord - 1) / OptionsInWord;
    if (wordCount > 0) outOfDate = static_cast<u8>(outOfDate & ~bufferBit);
    for (s32 word = 0; word < wordCount; ++word) {
        for (u32 bits = pBufferWords[word]; bits != 0; bits &= bits - 1) {
            const ShaderOption& option = pResource->pOptions[word * OptionsInWord + std::countr_zero(bits)];
            if (option.offset == 0) continue;
            std::memcpy(pBlock + option.offset - 1, &option.pValues[option.GetChoice(pKeys)], sizeof(u32));
        }
    }
    if (changedWordCount > 0) std::memset(pBufferWords, 0, static_cast<usize>(changedWordCount) * sizeof(u32));
    if (buffer.IsCpuCached()) nvn::GetProcs().BufferFlushMappedRange(buffer.GetHandle(), 0, bufferSize);
}

Effects* Material::GetEffects() const {
    if ((flags & Flag_HasEffects) == 0) return nullptr;
    const MaterialExtension* pExtension = pExtensions;
    do {
        pExtension = pExtension->pNext;
    } while (pExtension->kind != MaterialExtension::Kind_Effects || pExtension->pOwner != this);
    return static_cast<Effects*>(pExtension->pValue);
}

Effects* Material::GetActiveEffects() const {
    Effects* pEffects = GetEffects();
    return pEffects != nullptr && pEffects->IsOn() ? pEffects : nullptr;
}

void BindParams(DrawState& state, const ShaderParams& params, u32 bufferIndex) {
    const u16 size = params.GetBlockSize();
    if (size == 0) return;
    const nn::gfx::GpuAddress address(nvn::GetProcs().BufferGetAddress(params.pBuffers[bufferIndex].GetHandle()));
    state.GetCommands().SetConstantBuffer(UniformSlot::Params, ShaderStage_Vertex, address, size);
    state.GetCommands().SetConstantBuffer(UniformSlot::Params, ShaderStage_Pixel, address, size);
}

void BindConstants(DrawState& state, const ConstantsRef& constants) {
    nn::gfx::CommandBuffer& cmd = state.GetCommands();
    cmd.SetConstantBuffer(UniformSlot::Pane, ShaderStage_Vertex, constants.address, ConstantsRef::UniformSize);
    cmd.SetConstantBuffer(UniformSlot::Pane, ShaderStage_Pixel, constants.address, ConstantsRef::UniformSize);
    if (constants.storageSize <= 0) return;
    nn::gfx::GpuAddress storage = constants.address;
    storage.Offset(constants.storageOffset);
    cmd.SetUnorderedAccessBuffer(StorageSlot::Pane, ShaderStage_Vertex, storage, static_cast<usize>(constants.storageSize));
    cmd.SetUnorderedAccessBuffer(StorageSlot::Pane, ShaderStage_Pixel, storage, static_cast<usize>(constants.storageSize));
}

void BindView(DrawState& state, const nn::gfx::GpuAddress& view) {
    state.GetCommands().SetConstantBuffer(UniformSlot::View, ShaderStage_Vertex, view, sizeof(View::Block));
}

void BindMask(DrawState& state, const nn::gfx::GpuAddress& mask) {
    state.GetCommands().SetConstantBuffer(UniformSlot::Mask, ShaderStage_Vertex, mask, kMaskBlockSize);
    state.GetCommands().SetConstantBuffer(UniformSlot::Mask, ShaderStage_Pixel, mask, kMaskBlockSize);
}

void Material::SetUp(DrawState& state, const GraphicsResource& resource, s32 program, const nn::gfx::GpuAddress& view, u32 bufferIndex,
                     const ConstantsRef& constants) const {
    if ((flags & Flag_HasProgram) == 0) return;
    nn::gfx::CommandBuffer& cmd = state.GetCommands();
    ppPrograms[program]->Bind(cmd);
    BindView(state, view);
    BindParams(state, *pParams, bufferIndex);
    BindConstants(state, constants);
    for (s32 i = 0; i < GetTextureCount() && i < static_cast<s32>(std::size(kTextureUnits)); ++i) {
        nn::gfx::DescriptorSlot texture = pTextures != nullptr ? pTextures[i].slot : resource.emptyTexture;
        if (!texture.IsValid()) texture = resource.emptyTexture;
        if (!texture.IsValid()) continue;
        cmd.SetTextureAndSampler(kTextureUnits[i], ShaderStage_Pixel, texture, resource.GetSampler(samplers[i]));
    }
    cmd.SetVertexState(&resource.vertexState);
}

}  // namespace ui2d
