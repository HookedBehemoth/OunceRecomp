// What is behind a memory pool (docs/graphics/memory.md). A pool's class is fixed when it is made, from its NVN flags and the
// role of the code that makes it (nn::gfx::PoolMaker), and so is where the CPU reads and writes it (vk::MemoryPool).
//
// The gsys GPU heap's pools serve every later allocation of the same flags, so their class comes from the flags alone. The heap
// needs no isolation by class: a block is taken only from a pool whose flags are the block's own, so a CPU-cached 0x24 block
// never shares a pool, nor a page, with a CPU-uncached 0x22 one.
#pragma once

#include "nn/gfx/gfx_NvnObject.h"
#include "nn/gfx/gfx_PoolRole.h"
#include "nn/types.h"

namespace vk {

/// No class is watched: the CPU's writes reach the GPU because the pool is one copy, or at named points
enum class PoolClass : u32 {
    Invalid = 0,   // no rule covers the flags in the role: fatal
    /// The game's storage alone. Never a GPU buffer: any such use is fatal
    HostOnly,
    /// Graphics memory only the GPU touches. The CPU has no address
    Vram,
    /// Graphics memory the GPU only reads, filled from the storage (in-place files' vertex and index data, which the game also
    /// reads on the CPU through its own pointer): copied once when it is made, then only where a file is read into it.
    /// Any other CPU write faults, a GPU write is fatal. The CPU's address: the storage
    Uploaded,
    /// Coherent, CPU-cached Vulkan memory: the CPU and the GPU read and write the same bytes, as on the console (the pools the
    /// CPU reads back). The CPU's address: the Vulkan mapping
    HostCached,
    /// Graphics memory the CPU writes (resizable BAR, required): the CPU-written heap pools (CPU-uncached, GPU-cached, 0x22:
    /// uniform blocks, vertex streams, reports), written straight into the only copy; the game double-buffers what the GPU may
    /// still read. The CPU's address: the Vulkan mapping
    Mapped,
};
inline constexpr u32 kPoolClassCount = 6;

/// Whether the pool is its Vulkan mapping alone: no one may touch the storage while the pool lives
constexpr bool IsOneCopy(PoolClass poolClass) { return poolClass == PoolClass::HostCached || poolClass == PoolClass::Mapped; }

/// Whether a one-copy pool starts with its storage's bytes, which go back at its end. A heap's pool does not: its storage is taken
/// from the heap for it and given back after it, so it starts with what its memory last held, as any memory of a heap does
constexpr bool KeepsStorageBytes(PoolClass poolClass, nn::gfx::PoolRole role) { return IsOneCopy(poolClass) && role != nn::gfx::PoolRole::Heap && role != nn::gfx::PoolRole::HeapCpuStepped; }

constexpr const char* GetPoolClassName(PoolClass poolClass) {
    constexpr const char* kNames[kPoolClassCount] = {"invalid", "host-only", "vram", "uploaded", "host-cached", "mapped"};
    return kNames[static_cast<u32>(poolClass)];
}
constexpr const char* GetPoolRoleName(nn::gfx::PoolRole role) {
    constexpr const char* kNames[] = {"none", "heap", "host", "images", "gpu-input", "shared", "dynamic", "heap-cpu-stepped"};
    const u32 index = static_cast<u32>(role);
    return index < sizeof(kNames) / sizeof(kNames[0]) ? kNames[index] : "?";
}

struct PoolClassification {
    PoolClass poolClass;
    const char* pWhyInvalid = nullptr;
};
/// The class of a pool with the flags in the role. (A virtual pool has no memory to classify)
constexpr PoolClassification ClassifyPool(nn::gfx::NvnMemoryPoolFlags flags, nn::gfx::PoolRole role) {
    using enum nn::gfx::NvnMemoryPoolFlags;
    using nn::gfx::NvnMemoryPoolFlags;
    using nn::gfx::PoolRole;
    constexpr NvnMemoryPoolFlags kCpu = CpuNoAccess | CpuUncached | CpuCached;
    constexpr NvnMemoryPoolFlags kGpu = GpuNoAccess | GpuUncached | GpuCached;
    if ((flags & ~(kCpu | kGpu | ShaderCode | Compressible | Physical | Virtual)) != NvnMemoryPoolFlags::None) return {PoolClass::Invalid, "unknown flag bits"};
    if (NN_UTIL_HAS_ANY(flags, Virtual)) return {PoolClass::Invalid, "a virtual pool has no memory to classify"};
    const NvnMemoryPoolFlags cpu = flags & kCpu;
    const NvnMemoryPoolFlags gpu = flags & kGpu;
    if (cpu != CpuNoAccess && cpu != CpuUncached && cpu != CpuCached) return {PoolClass::Invalid, "not exactly one CPU access flag"};
    if (gpu != GpuNoAccess && gpu != GpuUncached && gpu != GpuCached) return {PoolClass::Invalid, "not exactly one GPU access flag"};
    switch (role) {
    case PoolRole::Host:
    case PoolRole::Images:
        return {PoolClass::HostOnly};
    case PoolRole::Heap:
    case PoolRole::HeapCpuStepped:
    case PoolRole::Dynamic:
        if (NN_UTIL_HAS_ANY(flags, Physical)) return {PoolClass::HostOnly};   // (render-target storage: agl's DynamicTextureAllocator)
        if (NN_UTIL_HAS_ANY(flags, ShaderCode)) return {PoolClass::Invalid, "shader code in a CPU-written heap"};
        if (gpu == GpuNoAccess) return {PoolClass::HostOnly};
        // (texels' storage: the images over it have memory of their own)
        if (cpu == CpuNoAccess) return {NN_UTIL_HAS_ANY(flags, Compressible) ? PoolClass::HostOnly : PoolClass::Vram};
        // CPU-cached memory is memory the CPU reads back (the GPU's results), and GPU-uncached memory is shared with the CPU
        // without caches: both are the console's bidirectional memory. CPU-uncached, GPU-cached memory is written by the CPU for
        // the GPU to read
        return {cpu == CpuCached || gpu == GpuUncached ? PoolClass::HostCached : PoolClass::Mapped};
    case PoolRole::GpuInput:
    case PoolRole::Shared:
        if (NN_UTIL_HAS_ANY(flags, Physical)) return {PoolClass::Invalid, "a physical pool outside a heap or image role"};
        if (gpu == GpuNoAccess) return {PoolClass::HostOnly};
        if (cpu == CpuNoAccess) return {PoolClass::Vram};
        return {role == PoolRole::Shared ? PoolClass::HostCached : PoolClass::Uploaded};
    case PoolRole::None:
        break;
    }
    return {PoolClass::Invalid, "no role: the pool's maker says none"};
}

}  // namespace vk
