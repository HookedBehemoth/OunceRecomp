#pragma once

#include "nn/types.h"

namespace nn::gfx {

class Device;

/// How a buffer is used (nn::gfx::GpuAccess), as far as it changes the alignment
enum BufferUsage : u32 {
    BufferUsage_Constant = 1u << 4,
    BufferUsage_UnorderedAccess = 1u << 6,
    BufferUsage_Query = 1u << 9,
    BufferUsage_Indirect = 1u << 11,
    BufferUsage_ShaderCode = 1u << 15,
    BufferUsage_ConditionalRender = 1u << 16,
    BufferUsage_TransformFeedback = 1u << 17,
    BufferUsage_TextureOrImage = 0x1a0,   // three uses
};

/// f_812bd260: the alignment a buffer of this use needs
u32 GetBufferAlignment(const Device* pDevice, u32 usage);

namespace detail {
void* MapBufferHandle(void* pHandle);
void FlushBufferHandle(void* pHandle, isize offset, usize size);
void InvalidateBufferHandle(void* pHandle, isize offset, usize size);
}  // namespace detail

/// A buffer's description in resource files (nn::gfx::BufferInfo's data): the size and the GPU access flags.
struct BufferInfoData {
    u32 size = 0;             // +0x00
    u32 gpuAccessFlags = 0;   // +0x04
    u8 reserved08[8] = {};    // +0x08
};
static_assert(sizeof(BufferInfoData) == 0x10);

/// A vertex buffer's state in resource files (nn::gfx::VertexBufferStateInfo's data): the stride and the instance
/// divisor.
struct VertexBufferStateInfoData {
    s32 stride = 0;           // +0x00
    u32 divisor = 0;          // +0x04
    u8 reserved08[8] = {};    // +0x08
};
static_assert(sizeof(VertexBufferStateInfoData) == 0x10);

class Buffer {
public:
    static constexpr u8 Flag_CpuCached = 1u << 1;

    bool IsCpuCached() const { return (m_Flags & Flag_CpuCached) != 0; }
    void* GetHandle() const { return m_pHandle; }
    /// f_80905130: a part of NVN's memory pool
    void Init(const Device* pDevice, u64 size, void* pPool, s64 poolOffset);
    /// f_8093d2e0
    void Finalize();
    bool IsInitialized() const { return m_IsInitialized != 0; }
    u64 GetGpuAddress() const;
    void SetHandle(void* pHandle) { m_pHandle = pHandle; }

    /// The NVN buffer is made where the object has room for it
    void* GetStorage() { return m_Buffer; }
    void SetInitialized(bool isCpuCached) {
        m_IsInitialized = 1;
        m_Flags = static_cast<u8>((m_Flags & 0xfc) | (isCpuCached ? Flag_CpuCached : 0));
    }

    void* Map() const { return detail::MapBufferHandle(m_pHandle); }

    void FlushMappedRange(isize offset, usize size) const {
        if (IsCpuCached()) {
            detail::FlushBufferHandle(m_pHandle, offset, size);
        }
    }

    void InvalidateMappedRange(isize offset, usize size) const {
        if (IsCpuCached()) {
            detail::InvalidateBufferHandle(m_pHandle, offset, size);
        }
    }

private:
    u8 m_IsInitialized = 0;                       // +0x00
    u8 m_Flags = 0;                               // +0x01
    [[maybe_unused]] u8 m_Reserved02[6] = {};     // +0x02
    void* m_pHandle = nullptr;                    // +0x08
    u8 m_Buffer[0x30] = {};                       // +0x10: NVN's
    [[maybe_unused]] u8 m_Reserved40[8] = {};

    friend struct BufferLayoutAssert;
};
static_assert(sizeof(Buffer) == 0x48);

struct BufferLayoutAssert {
    static_assert(NN_OFFSETOF(Buffer, m_Flags) == 0x01);
    static_assert(NN_OFFSETOF(Buffer, m_pHandle) == 0x08);
};

}  // namespace nn::gfx
