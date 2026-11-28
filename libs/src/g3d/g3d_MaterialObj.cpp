#include "nn/g3d/g3d_MaterialObj.h"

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

void MaterialObj::CalculateMaterial(s32 bufferIndex, void* pUniformBlock) const {
    if (!m_pRes || !pUniformBlock || !m_pParamValues) return;

    const ResShaderParamTable* pTable = m_pRes->GetParamTable();
    if (!pTable) return;

    const auto params = pTable->GetParams();
    if (params.empty()) return;

    const s32* pOffsets = m_pRes->GetUniformOffsets();
    const u32* pSharedMask = m_pRes->GetSharedDirtyMask();
    const usize wordCount = nn::util::DivideUp(params.size(), nn::util::BitArray::BitsPerWord);
    const u32* pCopyMask = m_Dirty.pCopyMasks
        ? (m_Dirty.pCopyMasks + wordCount * static_cast<usize>(bufferIndex))
        : nullptr;
    auto* pDstBase = static_cast<u8*>(pUniformBlock);

    for (usize word = 0; word < wordCount; ++word) {
        u32 bits = (pCopyMask ? pCopyMask[word] : 0u) | (pSharedMask ? pSharedMask[word] : 0u);
        if (bits == 0) continue;

        const usize topBitIndex = (word << 5) | 31u;
        while (bits != 0) {
            const s32 lead = nn::util::CountLeadingZeros(bits);
            const usize paramIndex = topBitIndex - static_cast<usize>(lead);
            const s32 blockOffset = pOffsets[paramIndex];
            const ResShaderParam& param = params[paramIndex];
            const u8* pSrc = m_pParamValues + param.GetOffset();

            if (blockOffset >= 0) {
                u8* pDst = pDstBase + blockOffset;
                if (!param.GetConvertCallback()) {
                    param.Convert(pDst, pSrc, m_pUserPtr);
                } else {
                    u8 scratch[0x80];
                    const u32 written = param.Convert(scratch, pSrc, m_pUserPtr);
                    const usize alignedBytes = nn::util::AlignUp(static_cast<usize>(written), 4);
                    nn::util::CopyMemory(pDst, scratch, alignedBytes);
                }
            }

            bits ^= (0x80000000u >> lead);
        }
    }
}

}  // namespace nn::g3d
