#include "nn/g3d/g3d_MaterialObj.h"

#include "nn/util/util_BytePtr.h"
#include "nn/util/util_Memory.h"

namespace nn::g3d {

void MaterialObj::SetDirtyFlag(usize paramIndex) {
    if (!m_Dirty.pSharedMask) return;
    nn::util::BitArray shared(m_Dirty.pSharedMask, static_cast<usize>(m_Dirty.wordCount) * nn::util::BitArray::BitsPerWord);
    shared.Set(paramIndex);
    m_Dirty.flags |= MaterialDirtyState::Flag_SharedPending;
}

void MaterialObj::SpreadDirtyFlag() {
    if ((m_Dirty.flags & MaterialDirtyState::Flag_SharedPending) == 0) return;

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
    m_Dirty.flags &= static_cast<u8>(~MaterialDirtyState::Flag_SharedPending);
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
