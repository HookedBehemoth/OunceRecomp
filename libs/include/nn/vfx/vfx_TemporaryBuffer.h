#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_MemoryPool.h"

#include <string_view>

#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace nn::vfx {

class TemporaryBuffer {
public:
    static constexpr u64 ViewBlockSize = 0x210;

    /// copyCount copies in a part of a memory pool (the game's also takes a name, which it does not use)
    GUEST_REPLACE(vfx_buffer_init) void Init(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pMemoryPool, u32 poolType, s64 poolOffset, u64 size, s32 copyCount,
              u32 usage);
    /// f_812bcca0
    GUEST_REPLACE(vfx_temporary_buffer_finalize) void Finalize();
    bool IsValid() const { return m_IsValid == 1; }
    void Release() {}   // vfx_ring_buffer_release: ends a Map
    u8* Map(s32 copy) const;
    /// f_80105e60: where a copy starts on the GPU
    nn::gfx::GpuAddress GetSlotAddress(s32 copy) const {
        return nn::gfx::GpuAddress(m_BaseAddress.GetValue() + m_Stride * static_cast<u64>(static_cast<s64>(copy)),
                                   m_BaseAddress.GetExtra());
    }
    void Flush() const;

    void BindConstantBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage, s32 copy) const;
    void BindStorageBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage, s32 copy) const;

    bool UploadBlock(nn::gfx::GpuAddress* pOutAddress, u64* pCursor, const void* pSrc, usize size, s32 slot,
                     u64 alignment) const;

    u64 GetStride() const { return m_Stride; }
    const nn::gfx::GpuAddress& GetBaseAddress() const { return m_BaseAddress; }
    nn::gfx::Buffer& GetBuffer() { return m_Buffer; }
    const nn::gfx::Buffer& GetBuffer() const { return m_Buffer; }
    u64 GetSize() const { return m_Size; }
    u64 GetTotalSize() const { return m_FlushSize; }
    s64 GetPoolOffset() const { return m_PoolOffset; }

private:
    u8 m_IsValid = 0;                             // +0x00
    u8 m_CopyCount = 0;
    u8 m_Reserved02[2] = {};
    u32 m_Usage = 0;
    u64 m_Stride = 0;                             // +0x08
    nn::gfx::GpuAddress m_BaseAddress{};          // +0x10
    nn::gfx::Buffer m_Buffer{};                   // +0x20
    u64 m_Size = 0;                               // +0x68
    void* m_pMemoryPool = nullptr;                // +0x70
    s64 m_PoolOffset = 0;
    u32 m_PoolType = 0;                           // +0x80
    u32 m_Reserved84 = 0;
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

/// f_8087b860: a pool's size for a buffer of copies (the buffer's size rounded to the pool's granularity)
u64 CalcPoolMemorySize(const nn::gfx::Device* pDevice, u32 poolProperty, u64 size, s32 copyCount, u32 gpuAccess);

/// A memory pool with what it was made from
struct CoreMemoryPool {
    nn::gfx::MemoryPool pool{};
    nn::gfx::MemoryPoolInfoData info{};           // +0x120

    /// Over the memory, labelled with the name. Its role is Shared: the CPU's setters and the compute programs write
    /// Vfx's buffers, and the CPU reads some back
    GUEST_REPLACE(vfx_memory_pool_init) void Init(const nn::gfx::Device* pDevice, u32 poolProperty, u8* pMemory, u64 size, const char* pName);
};
static_assert(NN_OFFSETOF(CoreMemoryPool, info) == 0x120);

struct CoreRingBuffer {
    TemporaryBuffer buffer{};                     // +0x000
    CoreMemoryPool memory{};                      // +0x090: its own, over CorePoolMemory
    u8 reserved1c8[0x1d0 - 0x090 - sizeof(CoreMemoryPool)] = {};

    /// f_8087b8b0: the pool over the memory, and the buffer at its start
    void Init(const nn::gfx::Device* pDevice, u32 poolProperty, void* pMemory, u64 memorySize, u64 size,
              s32 copyCount, u32 gpuAccess, std::string_view name);
    /// f_812bcf50: the buffer and its pool, when the buffer is valid
    void Finalize(const nn::gfx::Device* pDevice);
};
static_assert(NN_OFFSETOF(CoreRingBuffer, memory) == 0x90);

/// A ring buffer's pool's memory (from the system's heap)
struct CorePoolMemory {
    void* pMemory = nullptr;
    u64 size = 0;
};
static_assert(sizeof(CorePoolMemory) == 0x10);
static_assert(sizeof(CoreRingBuffer) == 0x1d0);

struct CoreCursorTable {
    u64* pCursors = nullptr;                      // +0x00: one per buffer copy
    s32 count = 0;
    s32 capacity = 0;
    u8 isSetUp = 0;
    u8 isFreeNeeded = 0;
    u8 reserved12[6] = {};
};
static_assert(sizeof(CoreCursorTable) == 0x18);

struct CoreSortRunStorage {
    u8* pBuffer = nullptr;                        // +0x00
    u64 sizeBytes = 0;                            // +0x08
};
static_assert(sizeof(CoreSortRunStorage) == 0x10);

}  // namespace nn::vfx
