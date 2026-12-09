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
    bool IsValid() const { return m_IsValid == 1; }
    u8* GetMapped(s32 copy) const { return m_pMapped + m_Stride * static_cast<s64>(copy); }
    /// copyCount copies of size bytes in memory already there
    void Init(const nn::gfx::Device* pDevice, u8* pMapped, const nn::gfx::GpuAddress& address, s64 size, s32 copyCount,
              u32 usage);

    u64 GetSize() const { return m_Size; }
    nn::gfx::GpuAddress GetCopyAddress(s32 copy) const;
    void Reset() { *this = EmitterBuffer{}; }   // f_812bce80: all of it 0

private:

    u8 m_IsValid = 0;                             // +0x00
    u8 m_CopyCount = 0;
    u8 m_Reserved02[6] = {};
    u64 m_Stride = 0;                             // +0x08
    nn::gfx::GpuAddress m_BaseAddress{};          // +0x10
    u8* m_pMapped = nullptr;                      // +0x20
    u64 m_MappedSize = 0;
    u64 m_Size = 0;                               // +0x30
    u64 m_TotalSize = 0;                          // all copies

    friend struct EmitterBufferLayoutAssert;
};
static_assert(sizeof(EmitterBuffer) == 0x40);

class EmitterBlock {
public:
    static constexpr usize BlockSize = 0x1d0;

    void BindSlots(nn::gfx::CommandBuffer* pCmd, const BufferSlots& slots, s32 copy) const;
    bool IsValid() const { return m_IsValid == 1; }
    u8* GetMapped(s32 copy) const { return m_pMapped + m_Stride * static_cast<s64>(copy); }
    /// copyCount copies in memory already there
    void Init(const nn::gfx::Device* pDevice, u8* pMapped, const nn::gfx::GpuAddress& address, s32 copyCount, u32 usage);
    void BindComputeSlot(nn::gfx::CommandBuffer* pCmd, const BufferSlots& slots, s32 copy) const;

    nn::gfx::GpuAddress GetCopyAddress(s32 copy) const;
    void Reset() { *this = EmitterBlock{}; }   // all of it 0

private:

    u8 m_IsValid = 0;                             // +0x00
    u8 m_CopyCount = 0;
    u8 m_Reserved02[6] = {};
    u8* m_pMemory = nullptr;                      // +0x08
    u64 m_MemorySize = 0;
    u8* m_pMapped = nullptr;                      // +0x18
    nn::gfx::GpuAddress m_BaseAddress{};          // +0x20
    u64 m_Stride = 0;                             // +0x30
    u64 m_TotalSize = 0;                          // all copies

    friend struct EmitterBufferLayoutAssert;
};
static_assert(sizeof(EmitterBlock) == 0x40);

void BindRingBufferSlots(nn::gfx::CommandBuffer* pCmd, const TemporaryBuffer* pBuffer, const BufferSlots& slots,
                         s32 copy);

struct EmitterBufferLayoutAssert {
    static_assert(NN_OFFSETOF(EmitterBuffer, m_Stride) == 0x08);
    static_assert(NN_OFFSETOF(EmitterBuffer, m_BaseAddress) == 0x10);
    static_assert(NN_OFFSETOF(EmitterBuffer, m_Size) == 0x30);
    static_assert(NN_OFFSETOF(EmitterBuffer, m_pMapped) == 0x20);
    static_assert(NN_OFFSETOF(EmitterBlock, m_pMapped) == 0x18);

    static_assert(NN_OFFSETOF(EmitterBlock, m_BaseAddress) == 0x20);
    static_assert(NN_OFFSETOF(EmitterBlock, m_Stride) == 0x30);
};

}  // namespace nn::vfx
