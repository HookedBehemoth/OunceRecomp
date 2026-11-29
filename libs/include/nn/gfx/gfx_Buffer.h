#pragma once

#include "nn/types.h"

namespace nn::gfx {

namespace detail {
void* MapBufferHandle(void* pHandle);
void FlushBufferHandle(void* pHandle, isize offset, usize size);
}  // namespace detail

class Buffer {
public:
    static constexpr u8 Flag_CpuCached = 1u << 1;

    bool IsCpuCached() const { return (m_Flags & Flag_CpuCached) != 0; }
    void* GetHandle() const { return m_pHandle; }
    void SetHandle(void* pHandle) { m_pHandle = pHandle; }

    void* Map() const { return detail::MapBufferHandle(m_pHandle); }

    void FlushMappedRange(isize offset, usize size) const {
        if (IsCpuCached()) {
            detail::FlushBufferHandle(m_pHandle, offset, size);
        }
    }

private:
    [[maybe_unused]] u8 m_Reserved00 = 0;         // +0x00
    u8 m_Flags = 0;                               // +0x01
    [[maybe_unused]] u8 m_Reserved02[6] = {};     // +0x02
    void* m_pHandle = nullptr;                    // +0x08
    [[maybe_unused]] u8 m_Reserved10[0x38] = {};  // +0x10

    friend struct BufferLayoutAssert;
};
static_assert(sizeof(Buffer) == 0x48);

struct BufferLayoutAssert {
    static_assert(NN_OFFSETOF(Buffer, m_Flags) == 0x01);
    static_assert(NN_OFFSETOF(Buffer, m_pHandle) == 0x08);
};

}  // namespace nn::gfx
