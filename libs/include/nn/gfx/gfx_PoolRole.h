#pragma once

#include "nn/types.h"

namespace nn::gfx {

/// What a memory pool is for: with its flags, it picks what the host backs the pool with (vk/vk_PoolClass.h)
enum class PoolRole : s32 {
    None = 0,       // a pool made with none is fatal
    Heap = 1,       // the gsys GPU heap's: the flags alone decide
    Host = 2,       // read by the host only: descriptors, shader code, tables
    Images = 3,     // texture or render-target storage: the host's images, never a GPU buffer
    GpuInput = 4,   // data the CPU writes and the GPU only reads: in-place files' vertex and index data
    Shared = 5,     // the CPU and the GPU both write or read it
    Dynamic = 6,    // an allocator the CPU fills while the game runs: the flags alone decide
    HeapCpuStepped = 7,   // the gsys GPU heap's, for blocks the CPU reads and writes cell by cell every frame: as Heap, kept in
                          // system memory where the host has a choice
};

/// Who makes a memory pool (named in the log and in the fatal error of a pool that no rule covers), and what for
struct PoolMaker {
    PoolRole role = PoolRole::None;
    const char* pName = nullptr;
};

}  // namespace nn::gfx
