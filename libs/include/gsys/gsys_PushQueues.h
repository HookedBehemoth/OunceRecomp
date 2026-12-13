// The pushes on the water's surface and on the fluid: objects queue them, and each frame writes the queued ones to a
// uniform block that the simulation's shaders read.
#pragma once

#include "engine/engine_Boundary.h"

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_PointerRing.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_MathTypes.h"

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

struct WaterSurfaceParamHolder;   // gsys_Water.h
struct WaterSurfaceRecord;        // gsys_Water.h

/// A push on the water's surface
struct WaterPush {
    u32 next = 0;                  // +0x00: of the unused ones
    nn::util::Float3 start{};      // +0x04
    nn::util::Float3 end{};        // +0x10
    nn::util::Float3 velocity{};   // +0x1c
    f32 strength = 0.0f;           // +0x28
    s32 frames = 0;                // +0x2c: how many more it is written
    s32 delay = 0;                 // +0x30: frames before that
    f32 decay = 0.0f;              // +0x34: of the strength, a frame
    u8 isLine = 0;                 // +0x38: told to the shader (1: segment, 0: point)
    u8 reserved39[3] = {};
};
static_assert(NN_OFFSETOF(WaterPush, start) == 0x04);
static_assert(NN_OFFSETOF(WaterPush, end) == 0x10);
static_assert(NN_OFFSETOF(WaterPush, velocity) == 0x1c);
static_assert(NN_OFFSETOF(WaterPush, strength) == 0x28);
static_assert(NN_OFFSETOF(WaterPush, isLine) == 0x38);
static_assert(sizeof(WaterPush) == 0x3c);

struct WaterPushQueue {
    u8 turn = 0;                   // +0x00: 0 and 1 by turns
    u8 reserved01[7] = {};
    agl::UniformBlock block;       // +0x08: the count, then three vectors a push
    PointerRing<WaterPush> ring;   // +0x90
    FreeItems<WaterPush> unused;   // +0xb8
};
static_assert(NN_OFFSETOF(WaterPushQueue, ring) == 0x90);
static_assert(NN_OFFSETOF(WaterPushQueue, unused) == 0xb8);
static_assert(sizeof(WaterPushQueue) == 0xc8);

/// The water surface, its queues
struct WaterPushes {
    static constexpr s32 QueueCount = 2;
    static constexpr u32 Flag_Pushed = 1u << 7;   // something pushes it this frame

    u8 reserved00[8] = {};
    u32 flags = 0;                                         // +0x008: EnvWaterSurface's
    u8 isOn = 0;                                           // +0x00c: 1 when set up
    u8 reserved0d[0x1b] = {};
    const WaterSurfaceRecord* pRecords = nullptr;          // +0x028
    WaterPushQueue queues[QueueCount];                     // +0x030
    u8 reserved1c0[0x28] = {};
    const WaterSurfaceParamHolder* pParamHolder = nullptr; // +0x1e8

    /// f_8049bac0: writes the queued pushes to the blocks and queues those with frames left again
    GUEST_REPLACE(scene_water_pushes_write) void Write();
    /// f_805db6f0: queues a weapon/collider segment ripple into queue 0
    GUEST_REPLACE(scene_water_push_weapon) void PushWeapon(const nn::util::Float3& start, const nn::util::Float3& end,
                    const nn::util::Float3& velocity, f32 radius);
    /// f_831fb020: queues a splash/point ripple into queue 1
    GUEST_REPLACE(scene_water_push_splash) void PushSplash(const nn::util::Float3& pos, const nn::util::Float3& velocity, bool isLine,
                    f32 endX, f32 strength, f32 endZ);

private:
    bool Write(WaterPushQueue& queue);   // whether it had any
};
static_assert(NN_OFFSETOF(WaterPushes, isOn) == 0x0c);
static_assert(NN_OFFSETOF(WaterPushes, pRecords) == 0x28);
static_assert(NN_OFFSETOF(WaterPushes, queues) == 0x30);
static_assert(NN_OFFSETOF(WaterPushes, pParamHolder) == 0x1e8);

/// A push on the fluid
struct FluidPush {
    u32 next = 0;                  // +0x00: of the unused ones; else its kind
    f32 x = 0.0f;                  // +0x04
    f32 y = 0.0f;                  // +0x08
    f32 z = 0.0f;                  // +0x0c
    f32 unk10 = 0.0f;              // +0x10: a collider's end x; the effects' vorticity
    f32 unk14 = 0.0f;              // +0x14
    f32 unk18 = 0.0f;              // +0x18
    f32 velocityX = 0.0f;          // +0x1c
    f32 velocityY = 0.0f;          // +0x20
    f32 velocityZ = 0.0f;          // +0x24
    f32 unk28 = 0.0f;              // +0x28
    f32 strength = 0.0f;           // +0x2c
    s32 frames = 0;                // +0x30: how many more it is written
    s32 delay = 0;                 // +0x34: frames before that
    f32 decay = 0.0f;              // +0x38: of the strength, a frame
    f32 unk3c = 0.0f;              // +0x3c
};
static_assert(NN_OFFSETOF(FluidPush, strength) == 0x2c);
static_assert(sizeof(FluidPush) == 0x40);

/// The fluid's pushes of a kind (EnvFluid::forceBlocks). One ring is read while the other is filled, by turns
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

/// f_8049ce90: writes the fluid's queued pushes to the blocks and queues those with frames left again
GUEST_REPLACE(scene_fluid_pushes_write) void WriteFluidPushes(EnvFluid& fluid, f32 frameStep);
/// f_831e4a50: queues a collider push into the fluid's force queue 3
GUEST_REPLACE(scene_fluid_push_collider) void PushFluidCollider(EnvFluid& fluid, const nn::util::Float3& start, const nn::util::Float3& end,
                       const nn::util::Float3& velocity, bool isLine, f32 radius);

}  // namespace gsys
