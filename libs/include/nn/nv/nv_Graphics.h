#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// NVIDIA's graphics library set-up the framework does first at boot (sead_framework_graphics_init's): the imports'
// stubs of the SDK's lifted code

namespace sead {
class Heap;
}

namespace nn::mem {
struct SdkStandardAllocator;
}

namespace nv {

/// The graphics library's allocator: the game's functions allocate(size, alignment, user), free(memory, user) and
/// reallocate(memory, size, user), and their user (the framework's: a heap, or null: aligned_alloc)
GUEST_CALL(sys_nv_set_graphics_allocator) void SetGraphicsAllocator(engine::GuestCode allocate, engine::GuestCode free,
                                                                    engine::GuestCode reallocate, sead::Heap* pUser);
/// The library made, its memory its allocator's (none given)
GUEST_CALL(sys_nv_initialize_graphics) void InitializeGraphics(u8* pMemory, u64 size);
/// The developer tools' allocator: the same three functions over an SDK allocator
GUEST_CALL(sys_nv_set_graphics_devtools_allocator) void SetGraphicsDevtoolsAllocator(
    engine::GuestCode allocate, engine::GuestCode free, engine::GuestCode reallocate,
    nn::mem::SdkStandardAllocator* pUser);

/// The GPU driver's memory statistics (its members are not looked up: nothing here fills them)
struct MemoryInfo {
    u8 statistics[0x40];
};
static_assert(sizeof(MemoryInfo) == 0x40);
/// The statistics from the driver's service, which there is none of here (its lock is never set up): zeros, as the SDK
/// reports with no driver attached
GUEST_REPLACE_SDK() void GetGraphicsMemoryInfo(MemoryInfo* pInfo);

}  // namespace nv
