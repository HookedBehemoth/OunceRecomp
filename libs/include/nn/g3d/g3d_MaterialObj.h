#pragma once

#include "nn/g3d/g3d_MemoryBlock.h"
#include "nn/g3d/g3d_ResShaderParam.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/types.h"
#include "nn/util/util_BitArray.h"
#include "nn/util/util_ResDic.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_EnumFlags.h"

namespace nn::gfx {
class TextureView;
}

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
    u16 GetParamCount() const { return m_ParamCount; }
    u16 GetValueSize() const { return m_ValueSize; }
    const nn::util::ResDic* GetParamDic() const { return m_pParamDic; }

private:
    [[maybe_unused]] u8 m_Reserved00[0x20] = {};  // +0x00
    const ResShaderParam* m_pParams = nullptr;    // +0x20
    const nn::util::ResDic* m_pParamDic = nullptr;   // +0x28
    [[maybe_unused]] u8 m_Reserved30[0x1a] = {};  // +0x30
    u16 m_ParamCount = 0;                         // +0x4a
    u16 m_ValueSize = 0;                          // +0x4c: the bytes of a material's parameter values
    [[maybe_unused]] u8 m_Pad4e[2] = {};          // +0x4e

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

    bool IsVisible() const { return (m_Flags & 1u) != 0; }
    const char* GetName() const { return m_pName->text; }
    const nn::util::ResDic* GetSamplerDic() const { return m_pSamplerDic; }
    u32 GetParamCount() const { return GetParamTable() ? GetParamTable()->GetParamCount() : 0; }
    usize GetValueSize() const { return GetParamTable() ? GetParamTable()->GetValueSize() : 0; }
    const void* GetValues() const { return m_pValues; }
    const nn::gfx::TextureView* GetTexture(u32 index) const { return m_ppTextures[index]; }
    u64 GetTextureDescriptor(u32 index) const { return m_pTextureDescriptors[index]; }
    u8 GetSamplerCount() const { return m_SamplerCount; }
    u8 GetTextureCount() const { return m_TextureCount; }

    const s32* GetUniformOffsets() const { return m_pUniformOffsets; }
    const u32* GetSharedDirtyMask() const { return m_pSharedDirtyMask; }
    bool IsAlwaysWrite() const { return m_AlwaysWrite != 0; }
    u16 GetBlockSize() const { return m_BlockSize; }

private:
    [[maybe_unused]] u8 m_Reserved00[0x04] = {};                // +0x00
    u32 m_Flags = 0;                                            // +0x04: bit 0: visible
    const nn::util::ResString* m_pName = nullptr;               // +0x08
    const ResShaderParamTable* const* m_ppParamTable = nullptr; // +0x10
    const nn::gfx::TextureView* const* m_ppTextures = nullptr;  // +0x18
    [[maybe_unused]] u8 m_Reserved20[0x18] = {};                // +0x20
    const nn::util::ResDic* m_pSamplerDic = nullptr;            // +0x38
    [[maybe_unused]] u8 m_Reserved40[0x18] = {};                // +0x40
    const void* m_pValues = nullptr;                            // +0x58: the parameters' values
    const s32* m_pUniformOffsets = nullptr;                     // +0x60
    [[maybe_unused]] u8 m_Reserved68[0x18] = {};                // +0x68
    const u32* m_pSharedDirtyMask = nullptr;                    // +0x80
    [[maybe_unused]] u8 m_Reserved88[0x10] = {};                // +0x88
    const u64* m_pTextureDescriptors = nullptr;                 // +0x98
    [[maybe_unused]] u8 m_ReservedA0[0x02] = {};                // +0xa0
    u8 m_SamplerCount = 0;                                      // +0xa2
    u8 m_TextureCount = 0;                                      // +0xa3
    u16 m_AlwaysWrite = 0;                                      // +0xa4
    [[maybe_unused]] u8 m_ReservedA6[0x04] = {};                // +0xa6
    u16 m_BlockSize = 0;                                        // +0xaa: the bytes of a copy of the material block
    [[maybe_unused]] u8 m_ReservedAc[0x04] = {};                // +0xac

    friend struct MaterialLayoutAssert;
};

/// MaterialDirtyState::flags
enum class MaterialDirtyFlag : u8 {
    None = 0,
    SharedPending = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(MaterialDirtyFlag)

/// Which parameters were changed and which copies of the block are behind
struct MaterialDirtyState {
    static constexpr u8 AllCopiesDirty = 0xffu;

    /// The masks' bytes for this many parameters and copies
    static usize CalculateMemorySize(u32 paramCount, s32 copies) {
        const usize words = nn::util::DivideUp(usize(paramCount), nn::util::BitArray::BitsPerWord);
        return words * sizeof(u32) * static_cast<usize>(copies > 1 ? copies + 1 : 1);
    }
    /// One copy shares the mask; several have their own behind it
    void Initialize(s32 paramCount, s32 copies, u32* pMemory) {
        copyCount = copies;
        wordCount = static_cast<s32>(nn::util::DivideUp(usize(paramCount), nn::util::BitArray::BitsPerWord));
        activeCount = paramCount;
        flags = MaterialDirtyFlag::None;
        copyDirtyMask = 0;
        pSharedMask = paramCount < 1 ? nullptr : pMemory;
        pCopyMasks = paramCount < 1 || copies == 1 ? pSharedMask : pMemory + wordCount;
    }

    u32* pSharedMask = nullptr;  // +0x00
    u32* pCopyMasks = nullptr;   // +0x08
    s32 copyCount = 0;           // +0x10
    s32 wordCount = 0;           // +0x14
    s32 activeCount = 0;         // +0x18
    MaterialDirtyFlag flags = MaterialDirtyFlag::None;                // +0x1c
    u8 copyDirtyMask = 0;        // +0x1d
    u8 pad1e[2] = {};            // +0x1e
};
static_assert(sizeof(MaterialDirtyState) == 0x20);

class MaterialObj {
public:
    using TextureCallback = void (*)(MaterialObj* pMaterial, s32 sampler);
    enum Flag : u8 {
        Flag_BlocksMade = 1u << 0,   // SetupBlockBuffer made the blocks
    };

    /// What Initialize makes, and where in the memory
    struct InitializeArgument {
        const ResMaterial* pRes = nullptr;       // +0x00
        s32 copyCount = 1;                       // +0x08
        u8 pad0c[4] = {};                        // +0x0c
        MemoryLayout layout;                     // +0x10
        MemoryBlock dirtyMasks;                  // +0x20
        MemoryBlock values;                      // +0x40
        MemoryBlock textures;                    // +0x60
        MemoryBlock blocks;                      // +0x80
        MemoryBlock textureDescriptors;          // +0xa0

        void CalculateMemorySize();
    };

    /// Makes the material in the memory with the file's values and textures; false when the memory is too small
    bool Initialize(const InitializeArgument& arg, void* pMemory, usize memorySize);
    /// The alignment of its blocks (one per copy) in GPU memory
    usize GetBlockBufferAlignment(const nn::gfx::Device* pDevice) const;
    /// The bytes of its blocks (one per copy) in GPU memory
    usize CalculateBlockBufferSize(const nn::gfx::Device* pDevice) const;
    /// Its blocks (one per copy) made in the pool at the offset, when they fit in memorySize bytes (and there are any): whether they fit
    bool SetupBlockBuffer(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset, usize memorySize);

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
    const ResMaterial* GetResource() const { return m_pRes; }
    s32 GetCopyCount() const { return m_CopyCount; }
    /// A parameter's values, to be written: the parameter is dirty
    u8* EditParam(u32 paramIndex);
    const u8* GetParamValues() const { return m_pParamValues; }
    /// Changed since the flags were cleared (of a parameter with a place in the block)
    bool IsDirty(u32 paramIndex) const { return (m_Dirty.pSharedMask[paramIndex / 32] >> paramIndex % 32 & 1u) != 0; }
    void ClearDirtyFlags();
    /// Tells the callback when it is another texture
    void SetTexture(u32 sampler, const nn::gfx::TextureView* pTexture, u64 descriptor);
    const nn::gfx::TextureView* GetTexture(u32 index) const { return m_ppTextures[index]; }
    u64 GetMaterialBlockSize() const { return m_BlockSize; }
    bool HasBlocks() const { return (m_Flags & Flag_BlocksMade) != 0; }
    u8 GetDirtyBufferMask() const { return m_Dirty.copyDirtyMask; }
    void ClearDirtyBufferMask(s32 bufferIndex) {
        m_Dirty.copyDirtyMask &= static_cast<u8>(~(1u << bufferIndex));
    }

private:
    /// The dirty masks: every parameter with a place in the block, every copy clean; then the blocks
    void SetupBlocks(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset);

    const ResMaterial* m_pRes = nullptr;          // +0x00
    u8 m_Flags = 0;                               // +0x08: bit 0: the blocks exist
    u8 m_CopyCount = 0;                           // +0x09
    u8 m_Reserved0a[0x06] = {};                   // +0x0a
    MaterialDirtyState m_Dirty;                   // +0x10
    void* m_pMemoryPool = nullptr;                // +0x30: the blocks' memory ...
    u64 m_MemoryPoolOffset = 0;                   // +0x38: ... and their place in it
    const nn::gfx::Buffer* m_pBuffers = nullptr;  // +0x40
    u8* m_pParamValues = nullptr;                 // +0x48
    const nn::gfx::TextureView** m_ppTextures = nullptr;   // +0x50
    u64* m_pTextureDescriptors = nullptr;         // +0x58
    u64 m_BlockSize = 0;                          // +0x60
    const void* m_pUserPtr = nullptr;             // +0x68
    void* m_pMemory = nullptr;                    // +0x70
    TextureCallback m_pTextureCallback = nullptr; // +0x78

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
    static_assert(NN_OFFSETOF(ResMaterial, m_BlockSize) == 0xaa);

    static_assert(NN_OFFSETOF(MaterialDirtyState, copyCount) == 0x10);
    static_assert(NN_OFFSETOF(MaterialDirtyState, wordCount) == 0x14);
    static_assert(NN_OFFSETOF(MaterialDirtyState, activeCount) == 0x18);
    static_assert(NN_OFFSETOF(MaterialDirtyState, flags) == 0x1c);
    static_assert(NN_OFFSETOF(MaterialDirtyState, copyDirtyMask) == 0x1d);

    static_assert(NN_OFFSETOF(ResShaderParamTable, m_ValueSize) == 0x4c);
    static_assert(NN_OFFSETOF(ResMaterial, m_ppTextures) == 0x18);
    static_assert(NN_OFFSETOF(ResMaterial, m_pValues) == 0x58);
    static_assert(NN_OFFSETOF(ResMaterial, m_pTextureDescriptors) == 0x98);
    static_assert(NN_OFFSETOF(ResMaterial, m_SamplerCount) == 0xa2);
    static_assert(sizeof(ResMaterial) == 0xb0);
    static_assert(sizeof(MaterialObj::InitializeArgument) == 0xc0);
    static_assert(NN_OFFSETOF(MaterialObj, m_pMemoryPool) == 0x30);
    static_assert(NN_OFFSETOF(MaterialObj, m_ppTextures) == 0x50);
    static_assert(NN_OFFSETOF(MaterialObj, m_pMemory) == 0x70);
    static_assert(NN_OFFSETOF(MaterialObj, m_Dirty) == 0x10);
    static_assert(NN_OFFSETOF(MaterialObj, m_pBuffers) == 0x40);
    static_assert(NN_OFFSETOF(MaterialObj, m_pParamValues) == 0x48);
    static_assert(NN_OFFSETOF(MaterialObj, m_BlockSize) == 0x60);
    static_assert(NN_OFFSETOF(MaterialObj, m_pUserPtr) == 0x68);
};

}  // namespace nn::g3d
