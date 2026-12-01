#pragma once

#include "nn/types.h"

namespace nn::gfx {

/// nn::gfx::MemoryPool for NVN (MemoryPoolImplData<NvnApi>): the NVNmemoryPool kept in the object, the memory it maps.
/// The methods are NVN's (nvnMemoryPoolGetFlags, Map, FlushMappedRange, InvalidateMappedRange) on that pool; they are
/// bound by the integration, not implemented here.
class MemoryPool {
public:
    /// nvnMemoryPoolGetFlags: nvn::MemoryPoolFlags
    u32 GetFlags() const;
    bool IsCpuCached() const;
    /// nvnMemoryPoolMap
    void* Map() const;
    /// nvnMemoryPoolFlushMappedRange; the engine calls it only for a CPU-cached pool
    void FlushMappedRange(isize offset, usize size) const;
    /// nvnMemoryPoolInvalidateMappedRange
    void InvalidateMappedRange(isize offset, usize size) const;

    void* GetNvnMemoryPool() const { return m_pNvnMemoryPool; }
    void* GetMemory() const { return m_pMemory; }

private:
    u8 m_State = 0;                       // +0x000
    u8 m_Flags = 0;                       // +0x001
    u8 m_Reserved02[6] = {};              // +0x002
    void* m_pNvnMemoryPool = nullptr;     // +0x008: points at m_NvnMemoryPool
    void* m_pMemory = nullptr;            // +0x010
    u8 m_NvnMemoryPool[0x100] = {};       // +0x018: the NVNmemoryPool
    void* m_pUserPtr = nullptr;           // +0x118

    friend struct MemoryPoolLayoutAssert;
};
static_assert(sizeof(MemoryPool) == 0x120);

struct MemoryPoolLayoutAssert {
    static_assert(NN_OFFSETOF(MemoryPool, m_pNvnMemoryPool) == 0x08);
    static_assert(NN_OFFSETOF(MemoryPool, m_pMemory) == 0x10);
    static_assert(NN_OFFSETOF(MemoryPool, m_NvnMemoryPool) == 0x18);
    static_assert(NN_OFFSETOF(MemoryPool, m_pUserPtr) == 0x118);
};

/// A texture view (nn::gfx::TextureView): known only by address here; descriptors refer to it, nothing reads it.
class TextureView;
/// A texture (nn::gfx::Texture): known only by address here.
class Texture;

}  // namespace nn::gfx
