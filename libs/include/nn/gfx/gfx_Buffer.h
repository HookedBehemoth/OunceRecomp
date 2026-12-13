#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"

namespace nn::gfx {

class Device;
class MemoryPool;

/// How a buffer is used (nn::gfx::GpuAccess), as far as it changes the alignment
enum BufferUsage : u32 {
    BufferUsage_Constant = 1u << 4,
    BufferUsage_UnorderedAccess = 1u << 6,
    BufferUsage_Indirect = 1u << 9,    // (GpuAccess_IndirectBuffer: the indirect draws' and dispatches' alignments)
    BufferUsage_Query = 1u << 11,      // (GpuAccess_QueryBuffer: the counters')
    BufferUsage_ShaderCode = 1u << 15,
    BufferUsage_ConditionalRender = 1u << 16,
    BufferUsage_TransformFeedback = 1u << 17,
    BufferUsage_TextureOrImage = 0x1a0,   // three uses
};

/// The alignment a buffer of this use needs: the largest of the device's for each use
GUEST_REPLACE(gfx_buffer_alignment_get) u32 GetBufferAlignment(const Device* pDevice, u32 usage);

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

struct NativeBuffer {
    u8 storage[0x30] = {};
};
static_assert(sizeof(NativeBuffer) == 0x30);

class Buffer {
public:
    static constexpr u8 Flag_CpuCached = 1u << 1;

    bool IsCpuCached() const { return (m_Flags & Flag_CpuCached) != 0; }
    void* GetHandle() const { return m_pHandle; }
    /// A part of the memory pool
    GUEST_REPLACE(gfx_buffer_init) void Init(const Device* pDevice, const BufferInfoData& info, const MemoryPool* pPool, s64 poolOffset);
    /// f_8093d2e0
    GUEST_REPLACE(gfx_buffer_finalize) void Finalize();
    bool IsInitialized() const { return m_IsInitialized != 0; }
    u64 GetGpuAddress() const;
    void SetHandle(void* pHandle) { m_pHandle = pHandle; }
    /// The GPU address of the buffer's start
    GUEST_REPLACE(gpu_buffer_address_get) void GetGpuAddress(GpuAddress* pOut) const;
    /// The alignment a buffer of the description needs (GetBufferAlignment of its GPU access flags)
    GUEST_REPLACE(gfx_buffer_info_alignment_get) static u32 GetBufferAlignment(const Device* pDevice, const BufferInfoData& info);

    /// The buffer's CPU mapping
    GUEST_REPLACE(gfx_buffer_map) void* Map() const;
    /// The range written by the CPU made visible to the GPU, when the buffer's pool is CPU-cached
    GUEST_REPLACE(gfx_buffer_flush_cached) void FlushMappedRange(isize offset, usize size) const;
    /// The CPU's cached copy of the range dropped before it reads what the GPU wrote, when the pool is CPU-cached
    GUEST_REPLACE(gfx_buffer_invalidate_cached) void InvalidateMappedRange(isize offset, usize size) const;

    static void Finalize(void* pNativeBuffer) { GetResourceBackend().BufferFinalize(pNativeBuffer); }
    static u64 GetAddress(const void* pNativeBuffer) { return GetResourceBackend().BufferGetAddress(pNativeBuffer); }
    static void* Map(const void* pNativeBuffer) { return GetResourceBackend().BufferMap(pNativeBuffer); }
    static void FlushMappedRange(const void* pNativeBuffer, s64 offset, u64 size) {
        GetResourceBackend().BufferFlushMappedRange(pNativeBuffer, offset, size);
    }
    static void InvalidateMappedRange(const void* pNativeBuffer, s64 offset, u64 size) {
        GetResourceBackend().BufferInvalidateMappedRange(pNativeBuffer, offset, size);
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
