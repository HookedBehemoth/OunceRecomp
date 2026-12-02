#pragma once

#include "nn/g3d/g3d_ResShaderParam.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/types.h"
#include "nn/util/util_BitArray.h"
#include "nn/util/util_BitUtil.h"

namespace nn::g3d {

class ResShaderParamTable {
public:
    void Initialize(const ResShaderParam* pParams, u16 paramCount) {
        m_pParams = pParams;
        m_ParamCount = paramCount;
    }

    nn::util::ArrayView<const ResShaderParam> GetParams() const {
        return nn::util::ArrayView<const ResShaderParam>(m_pParams, m_ParamCount);
    }

private:
    [[maybe_unused]] u8 m_Reserved00[0x20] = {};  // +0x00
    const ResShaderParam* m_pParams = nullptr;    // +0x20
    [[maybe_unused]] u8 m_Reserved28[0x22] = {};  // +0x28
    u16 m_ParamCount = 0;                         // +0x4a
    [[maybe_unused]] u8 m_Pad4c[4] = {};          // +0x4c

    friend struct MaterialLayoutAssert;
};

class ResMaterial {
public:
    void Initialize(const ResShaderParamTable* const* ppParamTable, const s32* pUniformOffsets,
                    const u32* pSharedDirtyMask, u16 alwaysWrite = 0) {
        m_ppParamTable = ppParamTable;
        m_pUniformOffsets = pUniformOffsets;
        m_pSharedDirtyMask = pSharedDirtyMask;
        m_AlwaysWrite = alwaysWrite;
    }

    const ResShaderParamTable* GetParamTable() const {
        return m_ppParamTable ? *m_ppParamTable : nullptr;
    }

    const s32* GetUniformOffsets() const { return m_pUniformOffsets; }
    const u32* GetSharedDirtyMask() const { return m_pSharedDirtyMask; }
    bool IsAlwaysWrite() const { return m_AlwaysWrite != 0; }

private:
    [[maybe_unused]] u8 m_Reserved00[0x10] = {};                // +0x00
    const ResShaderParamTable* const* m_ppParamTable = nullptr; // +0x10
    [[maybe_unused]] u8 m_Reserved18[0x48] = {};                // +0x18
    const s32* m_pUniformOffsets = nullptr;                     // +0x60
    [[maybe_unused]] u8 m_Reserved68[0x18] = {};                // +0x68
    const u32* m_pSharedDirtyMask = nullptr;                    // +0x80
    [[maybe_unused]] u8 m_Reserved88[0x1c] = {};                // +0x88
    u16 m_AlwaysWrite = 0;                                      // +0xa4
    [[maybe_unused]] u8 m_PadA6[2] = {};                        // +0xa6

    friend struct MaterialLayoutAssert;
};

struct MaterialDirtyState {
    static constexpr u8 Flag_SharedPending = 1u << 0;
    static constexpr u8 AllCopiesDirty = 0xffu;

    u32* pSharedMask = nullptr;  // +0x00
    u32* pCopyMasks = nullptr;   // +0x08
    s32 copyCount = 0;           // +0x10
    s32 wordCount = 0;           // +0x14
    s32 activeCount = 0;         // +0x18
    u8 flags = 0;                // +0x1c
    u8 copyDirtyMask = 0;        // +0x1d
    u8 pad1e[2] = {};            // +0x1e
};
static_assert(sizeof(MaterialDirtyState) == 0x20);

class MaterialObj {
public:
    void Initialize(const ResMaterial* pRes, u8* pParamValues, u32* pCopyMasks = nullptr, s32 copyCount = 1,
                    s32 wordCount = 0, const void* pUserPtr = nullptr) {
        m_pRes = pRes;
        m_pParamValues = pParamValues;
        m_Dirty.pCopyMasks = pCopyMasks;
        m_Dirty.copyCount = copyCount;
        m_Dirty.wordCount = wordCount;
        m_pUserPtr = pUserPtr;
    }

    void SetDirtyFlag(usize paramIndex);
    void SpreadDirtyFlag();
    /// Writes copy bufferIndex of the material block when it is dirty (or the shading always writes): the dirty
    /// parameters, then clears the copy's mask and flushes the block.
    void CalculateMaterial(s32 bufferIndex);
    /// The dirty parameters of copy bufferIndex into a block the caller holds (the copy's mask is not cleared).
    void CalculateMaterial(s32 bufferIndex, void* pUniformBlock) const;
    /// The parameters set in the copy's mask or the shading's shared mask, converted into the block at their offsets.
    void WriteDirtyParams(void* pUniformBlock, const u32* pCopyMask) const;

    const nn::gfx::Buffer* GetMaterialBlock(s32 bufferIndex) const {
        return m_pBuffers ? &m_pBuffers[bufferIndex] : nullptr;
    }
    u64 GetMaterialBlockSize() const { return m_BlockSize; }
    u8 GetDirtyBufferMask() const { return m_Dirty.copyDirtyMask; }
    void ClearDirtyBufferMask(s32 bufferIndex) {
        m_Dirty.copyDirtyMask &= static_cast<u8>(~(1u << bufferIndex));
    }

private:
    const ResMaterial* m_pRes = nullptr;          // +0x00
    u8 m_Reserved08[0x08] = {};                   // +0x08
    MaterialDirtyState m_Dirty;                   // +0x10
    u8 m_Reserved30[0x10] = {};                   // +0x30
    const nn::gfx::Buffer* m_pBuffers = nullptr;  // +0x40
    u8* m_pParamValues = nullptr;                 // +0x48
    u8 m_Reserved50[0x10] = {};                   // +0x50
    u64 m_BlockSize = 0;                          // +0x60
    const void* m_pUserPtr = nullptr;             // +0x68
    u8 m_Reserved70[0x10] = {};                   // +0x70

    friend struct MaterialLayoutAssert;
};
static_assert(sizeof(MaterialObj) == 0x80);

struct MaterialLayoutAssert {
    static_assert(NN_OFFSETOF(ResShaderParamTable, m_pParams) == 0x20);
    static_assert(NN_OFFSETOF(ResShaderParamTable, m_ParamCount) == 0x4a);

    static_assert(NN_OFFSETOF(ResMaterial, m_ppParamTable) == 0x10);
    static_assert(NN_OFFSETOF(ResMaterial, m_pUniformOffsets) == 0x60);
    static_assert(NN_OFFSETOF(ResMaterial, m_pSharedDirtyMask) == 0x80);
    static_assert(NN_OFFSETOF(ResMaterial, m_AlwaysWrite) == 0xa4);

    static_assert(NN_OFFSETOF(MaterialDirtyState, copyCount) == 0x10);
    static_assert(NN_OFFSETOF(MaterialDirtyState, wordCount) == 0x14);
    static_assert(NN_OFFSETOF(MaterialDirtyState, activeCount) == 0x18);
    static_assert(NN_OFFSETOF(MaterialDirtyState, flags) == 0x1c);
    static_assert(NN_OFFSETOF(MaterialDirtyState, copyDirtyMask) == 0x1d);

    static_assert(NN_OFFSETOF(MaterialObj, m_Dirty) == 0x10);
    static_assert(NN_OFFSETOF(MaterialObj, m_pBuffers) == 0x40);
    static_assert(NN_OFFSETOF(MaterialObj, m_pParamValues) == 0x48);
    static_assert(NN_OFFSETOF(MaterialObj, m_BlockSize) == 0x60);
    static_assert(NN_OFFSETOF(MaterialObj, m_pUserPtr) == 0x68);
};

}  // namespace nn::g3d
