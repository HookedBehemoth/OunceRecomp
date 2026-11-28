#pragma once

#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace nn::vfx {

class TemporaryBuffer {
public:
    static constexpr u64 ViewBlockSize = 0x210;

    u8* Map(s32 copy) const;
    void Flush() const;

    void BindConstantBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage, s32 copy) const;
    void BindStorageBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage, s32 copy) const;

    bool UploadBlock(nn::gfx::GpuAddress* pOutAddress, u64* pCursor, const void* pSrc, usize size, s32 slot,
                     u64 alignment) const;

    u64 GetSize() const { return m_Size; }

private:
    u8 m_Reserved00[8] = {};                      // +0x00
    u64 m_Stride = 0;                             // +0x08
    nn::gfx::GpuAddress m_BaseAddress{};          // +0x10
    nn::gfx::Buffer m_Buffer{};                   // +0x20
    u64 m_Size = 0;                               // +0x68
    u8 m_Reserved70[0x18] = {};                   // +0x70
    u64 m_FlushSize = 0;                          // +0x88

    friend struct TemporaryBufferLayoutAssert;
};
static_assert(sizeof(TemporaryBuffer) == 0x90);

struct TemporaryBufferLayoutAssert {
    static_assert(NN_OFFSETOF(TemporaryBuffer, m_Stride) == 0x08);
    static_assert(NN_OFFSETOF(TemporaryBuffer, m_BaseAddress) == 0x10);
    static_assert(NN_OFFSETOF(TemporaryBuffer, m_Buffer) == 0x20);
    static_assert(NN_OFFSETOF(TemporaryBuffer, m_Size) == 0x68);
    static_assert(NN_OFFSETOF(TemporaryBuffer, m_FlushSize) == 0x88);
};

}  // namespace nn::vfx
