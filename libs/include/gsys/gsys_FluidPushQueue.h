// The fluid's queues of pushes (EnvFluid's), and the lock-free list of unused items they and the water's queues take
// their pushes from.
#pragma once

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_PointerRing.h"
#include "nn/os/os_Atomic.h"
#include "nn/types.h"

namespace gsys {

/// A list of unused items, which threads take from and give back to without a lock
template <typename T>
struct FreeItems {
    static constexpr u64 NoItem = 0xffffffff;
    static constexpr u64 OneChange = 1ull << 32;

    T* pItems = nullptr;   // +0x00
    u64 first = NoItem;    // +0x08: the first unused item's index; above it a count of changes

    T* Take() {
        nn::os::AtomicRef<u64> head(first);
        u64 seen = head.load();
        for (;;) {
            const u64 index = seen & NoItem;
            if (index == NoItem) return nullptr;
            const u64 next = nn::os::AtomicRef<u32>(pItems[index].next).load(nn::os::MemoryOrder_Relaxed);
            if (head.compare_exchange_weak(seen, ((seen & ~NoItem) + OneChange) | next)) return &pItems[index];
        }
    }
    void Give(T& item) {
        nn::os::AtomicRef<u64> head(first);
        u64 seen = head.load();
        const u64 index = static_cast<u32>(&item - pItems);
        do {
            nn::os::AtomicRef<u32>(item.next).store(static_cast<u32>(seen), nn::os::MemoryOrder_Relaxed);
        } while (!head.compare_exchange_weak(seen, ((seen & ~NoItem) + OneChange) | index));
    }
};

struct FluidPush;   // gsys_PushQueues.h (the queue holds pointers to them)

/// The fluid's pushes of a kind (EnvFluid::forceQueues). One ring is read while the other is filled, by turns
struct FluidPushQueue {
    u8 turn = 0;                        // +0x00: the ring that is filled
    u8 reserved01[7] = {};
    agl::UniformBlock block;            // +0x08: the count, then three vectors a push
    PointerRing<FluidPush> rings[2];    // +0x90
    FreeItems<FluidPush> unused[2];     // +0xe0

    /// Queues a copy for the next frame (f_805dbc30)
    bool Push(const FluidPush& push);
};
static_assert(NN_OFFSETOF(FluidPushQueue, rings) == 0x90);
static_assert(NN_OFFSETOF(FluidPushQueue, unused) == 0xe0);
static_assert(sizeof(FluidPushQueue) == 0x100);

}  // namespace gsys
