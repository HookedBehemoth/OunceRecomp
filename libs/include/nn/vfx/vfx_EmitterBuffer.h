#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"

namespace nn::vfx {

enum BufferKind : s32 {
    BufferKind_Uniform = 3,
    BufferKind_Storage = 4,
};

struct BufferSlots {
    s8 vertexSlot = -1;     // +0x00
    s8 fragmentSlot = -1;   // +0x01
    u8 pad02[2] = {};       // +0x02
    BufferKind kind = BufferKind_Uniform;  // +0x04
};
static_assert(sizeof(BufferSlots) == 0x08);
static_assert(NN_OFFSETOF(BufferSlots, kind) == 0x04);

class EmitterBuffer {
public:
    void BindConstantBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage, s32 copy) const;
    void BindStorageBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage, s32 copy) const;
    void BindSlots(nn::gfx::CommandBuffer* pCmd, const BufferSlots& slots, BufferKind kind, s32 copy) const;

private:
    nn::gfx::GpuAddress GetCopyAddress(s32 copy) const;

    u8 m_Reserved00[8] = {};                      // +0x00
    u64 m_Stride = 0;                             // +0x08
    nn::gfx::GpuAddress m_BaseAddress{};          // +0x10
    u8 m_Reserved20[0x10] = {};                   // +0x20
    u64 m_Size = 0;                               // +0x30

    friend struct EmitterBufferLayoutAssert;
};
static_assert(sizeof(EmitterBuffer) == 0x38);

class EmitterBlock {
public:
    static constexpr usize BlockSize = 0x1d0;

    void BindSlots(nn::gfx::CommandBuffer* pCmd, const BufferSlots& slots, s32 copy) const;
    void BindComputeSlot(nn::gfx::CommandBuffer* pCmd, const BufferSlots& slots, s32 copy) const;

private:
    nn::gfx::GpuAddress GetCopyAddress(s32 copy) const;

    u8 m_Reserved00[0x20] = {};                   // +0x00
    nn::gfx::GpuAddress m_BaseAddress{};          // +0x20
    u64 m_Stride = 0;                             // +0x30

    friend struct EmitterBufferLayoutAssert;
};
static_assert(sizeof(EmitterBlock) == 0x38);

void BindRingBufferSlots(nn::gfx::CommandBuffer* pCmd, const TemporaryBuffer* pBuffer, const BufferSlots& slots,
                         s32 copy);

struct EmitterBufferLayoutAssert {
    static_assert(NN_OFFSETOF(EmitterBuffer, m_Stride) == 0x08);
    static_assert(NN_OFFSETOF(EmitterBuffer, m_BaseAddress) == 0x10);
    static_assert(NN_OFFSETOF(EmitterBuffer, m_Size) == 0x30);

    static_assert(NN_OFFSETOF(EmitterBlock, m_BaseAddress) == 0x20);
    static_assert(NN_OFFSETOF(EmitterBlock, m_Stride) == 0x30);
};

}  // namespace nn::vfx
