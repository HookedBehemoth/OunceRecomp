#pragma once

// The game's vfx system (gsys::VfxSystem: nn::vfx::System and what gsys keeps beside it). The engine builds it
// (gsys_vfx_mgr_init allocates 0x22e0 bytes, its ctor f_80f6b850) and game code reaches its heaps and its manager
// through their engine vtables, so the members after the System stay the engine's objects: libs reads this layout
// and calls their virtual functions through the game's vtables. Nothing here is constructed by the host.
#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace sead {
class Heap;
}  // namespace sead

namespace gsys {

/// The defaults (f_80f6b770) the manager overwrites from its caller's first 0x105 bytes
struct VfxSystemInfo {
    u8 systemInfo[0xc8] = {};   // nn::vfx::SystemInfo (defaults as f_8087bf90 + f_80f6b770)
    sead::Heap* pHeaps[5] = {};   // +0xc8: 3 and 4 only together
    u32 unkF0 = 0x100;
    u32 setHeapSize = 0x300000;    // +0xf4: heap A's size + a 0x100000 reserve
    u32 unkF8 = 0x500000;          // copied to VfxSystem +0x2268
    u32 systemHeapSize = 0x15e00000;   // +0xfc: heap B's size
    u32 managerHeapSize = 0x10000;     // +0x100: the manager's heap (+0x1038)
    u8 keepFlag = 1;                   // +0x104
    u8 reserved105[3] = {};
};
static_assert(sizeof(VfxSystemInfo) == 0x108);
static_assert(NN_OFFSETOF(VfxSystemInfo, pHeaps) == 0xc8);
static_assert(NN_OFFSETOF(VfxSystemInfo, setHeapSize) == 0xf4);
static_assert(NN_OFFSETOF(VfxSystemInfo, keepFlag) == 0x104);

/// A game sead heap behind the vfx Heap and Allocator interfaces (vtables: the Heap side, the Allocator side at +8)
struct VfxHeapAdaptor {
    const void* pHeapVtable = nullptr;
    const void* pAllocatorVtable = nullptr;
    sead::Heap* pHeap = nullptr;   // +0x10: (its vtable's +0x30 allocate, +0x38 free, +0x78 free size, +0x88/+0x90
                                   // allocatable size, +0xc8 dump)
};
static_assert(sizeof(VfxHeapAdaptor) == 0x18);

struct VfxSystem {
    u8 system[0xeb0];                   // nn::vfx::System (engine size)
    u64 creationTick;                   // +0xeb0
    VfxSystemInfo info;                 // +0xeb8
    VfxHeapAdaptor heapAdaptors[5];     // +0xfc0
    u64 reserved1038;
    u64 unk1040;                        // 0 when adaptors 3 / 4 are unused
    u8 names[0xf08];                    // +0x1048: f_80f6b3f0's object (unused by vfx)
    u8 setHeap[0x70];                   // +0x1f50: nn::vfx StandardHeap A (the sets)
    u8 systemHeap[0x70];                // +0x1fc0: B (the system)
    u8 heapC[0x70];                     // +0x2030: C (unused)
    u8 runtimeManager[0x180];           // +0x20a0: nn::vfx::RuntimeManager (the engine's)
    const void* pEmptyObjectVtable;     // +0x2220
    u64 reserved2228;
    const void* pModuleFactoryVtable;   // +0x2230: the DefaultModuleFactory (one vtable pointer)
    u8 counters[0x2264 - 0x2238];       // +0x2238
    u32 setHeapSize;                    // +0x2264
    u32 unk2268;                        // VfxSystemInfo::unkF8
    u8 counters226c[0x2274 - 0x226c];
    u32 heap2FreeSize;                  // +0x2274: heaps[2]'s free size at construction
    u8 counters2278[0x2290 - 0x2278];
    u8 mutex[0x20];                     // +0x2290: nn::os::MutexType (recursive)
    engine::GuestCode registerTexture;  // +0x22b0: the descriptor callbacks the manager stores
    engine::GuestCode releaseTexture;
    engine::GuestCode registerSampler;  // +0x22c0
    engine::GuestCode releaseSampler;
    f32 unk22d0;                        // 1.57
    u8 reserved22d4[0x22e0 - 0x22d4];
};
static_assert(sizeof(VfxSystem) == 0x22e0);
static_assert(NN_OFFSETOF(VfxSystem, info) == 0xeb8);
static_assert(NN_OFFSETOF(VfxSystem, heapAdaptors) == 0xfc0);
static_assert(NN_OFFSETOF(VfxSystem, unk1040) == 0x1040);
static_assert(NN_OFFSETOF(VfxSystem, setHeap) == 0x1f50);
static_assert(NN_OFFSETOF(VfxSystem, systemHeap) == 0x1fc0);
static_assert(NN_OFFSETOF(VfxSystem, runtimeManager) == 0x20a0);
static_assert(NN_OFFSETOF(VfxSystem, pModuleFactoryVtable) == 0x2230);
static_assert(NN_OFFSETOF(VfxSystem, setHeapSize) == 0x2264);
static_assert(NN_OFFSETOF(VfxSystem, heap2FreeSize) == 0x2274);
static_assert(NN_OFFSETOF(VfxSystem, mutex) == 0x2290);
static_assert(NN_OFFSETOF(VfxSystem, registerTexture) == 0x22b0);
static_assert(NN_OFFSETOF(VfxSystem, releaseSampler) == 0x22c8);
static_assert(NN_OFFSETOF(VfxSystem, unk22d0) == 0x22d0);

}  // namespace gsys
