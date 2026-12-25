#include "nn/g3d/g3d_MaterialObj.h"

#include <cstring>
#include <new>

#include "nn/util/util_BytePtr.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_BitUtil.h"

namespace nn::g3d {

void MaterialObj::InitializeArgument::CalculateMemorySize() {
    dirtyMasks.SetSize(MaterialDirtyState::CalculateMemorySize(pRes->GetParamCount(), copyCount), 8);
    values.SetSize(nn::util::AlignUp(pRes->GetValueSize(), 8), 8);
    textures.SetSize(sizeof(const nn::gfx::TextureView*) * pRes->GetTextureCount(), 8);
    blocks.SetSize(sizeof(nn::gfx::Buffer) * static_cast<usize>(copyCount), 8);
    textureDescriptors.SetSize(sizeof(u64) * pRes->GetTextureCount(), 8);

    layout.Reset();
    layout.Append(dirtyMasks);
    layout.Append(values);
    layout.Append(textures);
    layout.Append(blocks);
    layout.Append(textureDescriptors);
}

bool MaterialObj::Initialize(const InitializeArgument& arg, void* pMemory, usize memorySize) {
    if (!arg.layout.Fits(memorySize)) return false;

    const ResMaterial& res = *arg.pRes;
    m_pRes = &res;
    m_CopyCount = static_cast<u8>(arg.copyCount);
    m_pParamValues = arg.values.Get<u8>(pMemory);
    if (m_pParamValues != nullptr) std::memcpy(m_pParamValues, res.GetValues(), res.GetValueSize());
    m_ppTextures = arg.textures.Get<const nn::gfx::TextureView*>(pMemory);
    m_pTextureDescriptors = arg.textureDescriptors.Get<u64>(pMemory);
    m_pBuffers = arg.blocks.Get<nn::gfx::Buffer>(pMemory);
    m_Flags = 0;
    m_BlockSize = 0;
    m_pUserPtr = nullptr;
    m_pMemoryPool = nullptr;
    m_MemoryPoolOffset = 0;
    m_pMemory = pMemory;
    m_Dirty.Initialize(static_cast<s32>(res.GetParamCount()), m_CopyCount, arg.dirtyMasks.Get<u32>(pMemory));
    for (u32 i = 0; i < res.GetTextureCount(); ++i) {
        m_ppTextures[i] = res.GetTexture(i);
        m_pTextureDescriptors[i] = res.GetTextureDescriptor(i);
    }
    return true;
}

namespace {

nn::gfx::BufferInfoData MakeBlockInfo(const ResMaterial& res) {
    nn::gfx::BufferInfoData info;
    info.gpuAccessFlags = nn::gfx::BufferUsage_Constant;
    info.size = res.GetBlockSize();
    return info;
}

}  // namespace

usize MaterialObj::GetBlockBufferAlignment(const nn::gfx::Device* pDevice) const {
    return nn::gfx::Buffer::GetBufferAlignment(pDevice, MakeBlockInfo(*m_pRes));
}

usize MaterialObj::CalculateBlockBufferSize(const nn::gfx::Device* pDevice) const {
    return nn::util::AlignUp(usize(m_pRes->GetBlockSize()), GetBlockBufferAlignment(pDevice)) * m_CopyCount;
}

bool MaterialObj::SetupBlockBuffer(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset, usize memorySize) {
    const usize size = CalculateBlockBufferSize(pDevice);
    if (size != 0 && size <= memorySize) {
        m_pMemoryPool = pPool;
        m_MemoryPoolOffset = static_cast<u64>(offset);
        SetupBlocks(pDevice, pPool, offset);
    }
    return size <= memorySize;
}

void MaterialObj::SetupBlocks(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset) {
    const usize maskSize = static_cast<usize>(m_Dirty.wordCount) * sizeof(u32);
    if (m_Dirty.wordCount > 0) std::memset(m_Dirty.pSharedMask, 0, maskSize);
    m_Dirty.flags = m_Dirty.flags & ~MaterialDirtyFlag::SharedPending;
    const s32* pOffsets = m_pRes->GetUniformOffsets();
    for (s32 i = 0; i < m_Dirty.activeCount; ++i) {
        if (pOffsets[i] < 0) continue;
        m_Dirty.pSharedMask[i / 32] |= 1u << (i % 32);
        m_Dirty.flags = m_Dirty.flags | MaterialDirtyFlag::SharedPending;
    }
    if (m_Dirty.copyCount > 1 && m_Dirty.wordCount > 0) {
        for (s32 copy = 0; copy < m_Dirty.copyCount; ++copy) {
            std::memset(m_Dirty.pCopyMasks + copy * m_Dirty.wordCount, 0, maskSize);
        }
    }
    m_BlockSize = m_pRes->GetBlockSize();
    for (u32 copy = 0; copy < m_CopyCount; ++copy) {
        nn::gfx::BufferInfoData info;
        info.gpuAccessFlags = nn::gfx::BufferUsage_Constant;
        info.size = static_cast<u32>(m_BlockSize);
        auto* pBuffer = new (const_cast<nn::gfx::Buffer*>(&m_pBuffers[copy])) nn::gfx::Buffer;
        pBuffer->Init(pDevice, info, pPool, offset);
        offset += static_cast<s64>(nn::util::AlignUp(m_BlockSize, GetBlockBufferAlignment(pDevice)));
    }
    m_Flags = Flag_BlocksMade;
}

void MaterialObj::SetDirtyFlag(usize paramIndex) {
    if (!m_Dirty.pSharedMask) return;
    nn::util::BitArray shared(m_Dirty.pSharedMask, static_cast<usize>(m_Dirty.wordCount) * nn::util::BitArray::BitsPerWord);
    shared.Set(paramIndex);
    m_Dirty.flags = m_Dirty.flags | MaterialDirtyFlag::SharedPending;
}

void MaterialObj::ClearDirtyFlags() {
    for (s32 i = 0; i < m_Dirty.wordCount; ++i) m_Dirty.pSharedMask[i] = 0;
}

u8* MaterialObj::EditParam(u32 paramIndex) {
    if (m_pRes->GetUniformOffsets()[paramIndex] >= 0) SetDirtyFlag(paramIndex);
    return m_pParamValues + m_pRes->GetParamTable()->GetParams()[paramIndex].GetOffset();
}

void MaterialObj::SetTexture(u32 sampler, const nn::gfx::TextureView* pTexture, u64 descriptor) {
    const bool changed = m_ppTextures[sampler] != pTexture || m_pTextureDescriptors[sampler] != descriptor;
    m_ppTextures[sampler] = pTexture;
    m_pTextureDescriptors[sampler] = descriptor;
    if (changed && m_pTextureCallback != nullptr) m_pTextureCallback(this, static_cast<s32>(sampler));
}

void MaterialObj::SpreadDirtyFlag() {
    if (!NN_UTIL_HAS_ANY(m_Dirty.flags, MaterialDirtyFlag::SharedPending)) return;

    if (m_Dirty.copyCount >= 2 && m_Dirty.activeCount >= 1 && m_Dirty.wordCount >= 1) {
        for (s32 word = 0; word < m_Dirty.wordCount; ++word) {
            const u32 bits = m_Dirty.pSharedMask[word];
            for (s32 copy = 0; copy < m_Dirty.copyCount; ++copy) {
                m_Dirty.pCopyMasks[m_Dirty.wordCount * copy + word] |= bits;
            }
            m_Dirty.pSharedMask[word] = 0;
        }
    }

    m_Dirty.copyDirtyMask = MaterialDirtyState::AllCopiesDirty;
    m_Dirty.flags = m_Dirty.flags & ~MaterialDirtyFlag::SharedPending;
}

void MaterialObj::WriteDirtyParams(void* pUniformBlock, const u32* pCopyMask) const {
    const ResShaderParamTable* pTable = m_pRes->GetParamTable();
    if (!pTable) return;
    const auto params = pTable->GetParams();
    if (params.empty()) return;

    const s32* pOffsets = m_pRes->GetUniformOffsets();
    const u32* pSharedMask = m_pRes->GetSharedDirtyMask();
    const usize wordCount = nn::util::DivideUp(params.size(), nn::util::BitArray::BitsPerWord);

    // Per mask word, the parameters dirty in the copy or in the shading, highest index first.
    for (usize word = 0; word < wordCount; ++word) {
        u32 bits = pCopyMask[word] | (pSharedMask ? pSharedMask[word] : 0u);
        while (bits != 0) {
            const s32 lead = nn::util::CountLeadingZeros(bits);
            const usize paramIndex = word * nn::util::BitArray::BitsPerWord + (31 - lead);
            const ResShaderParam& param = params[paramIndex];
            void* pDst = nn::util::BytePtr(pUniformBlock, pOffsets[paramIndex]).Get();
            const u8* pSrc = m_pParamValues + param.GetOffset();

            if (!param.GetConvertCallback()) {
                param.Convert(pDst, pSrc, m_pUserPtr);
            } else {
                u8 converted[0x80];
                const u32 size = param.Convert(converted, pSrc, m_pUserPtr);
                nn::util::CopyMemory(pDst, converted, nn::util::AlignUp(static_cast<usize>(size), 4));
            }
            bits ^= 0x80000000u >> lead;
        }
    }
}

void MaterialObj::CalculateMaterial(s32 bufferIndex, void* pUniformBlock) const {
    if (!m_pRes || !pUniformBlock || !m_pParamValues || !m_pRes->GetParamTable()) return;
    const usize wordCount =
        nn::util::DivideUp(m_pRes->GetParamTable()->GetParams().size(), nn::util::BitArray::BitsPerWord);
    static constexpr u32 NoBits[0x10000 / nn::util::BitArray::BitsPerWord] = {};
    const u32* pCopyMask = m_Dirty.pCopyMasks ? m_Dirty.pCopyMasks + wordCount * static_cast<usize>(bufferIndex) : NoBits;
    WriteDirtyParams(pUniformBlock, pCopyMask);
}

void MaterialObj::CalculateMaterial(s32 bufferIndex) {
    if (m_BlockSize == 0) return;
    SpreadDirtyFlag();

    const u32 bit = 1u << (bufferIndex & 31);
    if ((m_Dirty.copyDirtyMask & bit) == 0 && !m_pRes->IsAlwaysWrite()) return;

    const nn::gfx::Buffer& buffer = m_pBuffers[bufferIndex];
    void* pBlock = buffer.Map();
    m_Dirty.copyDirtyMask &= static_cast<u8>(~bit);

    u32* pCopyMask = m_Dirty.pCopyMasks + m_Dirty.wordCount * bufferIndex;
    WriteDirtyParams(pBlock, pCopyMask);
    for (s32 word = 0; word < m_Dirty.wordCount; ++word) {
        pCopyMask[word] = 0;
    }
    buffer.FlushMappedRange(0, m_BlockSize);
}

}  // namespace nn::g3d
