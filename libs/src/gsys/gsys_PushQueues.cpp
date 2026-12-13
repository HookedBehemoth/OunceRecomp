#include "gsys/gsys_PushQueues.h"

#include <cstring>

#include "engine/engine_Deviation.h"
#include "nn/util/util_Math.h"
#include "ounce/ounce_Diagnostics.h"
#include "nn/util/util_MinMax.h"

#include "gsys/gsys_Water.h"

namespace gsys {

namespace {

constexpr s32 kCountMember = 0;
constexpr s32 kPushMember = 1;
constexpr s32 kVectorsPerPush = 3;

void WritePushVector(const agl::UniformBlock& block, s32 push, s32 vector, const nn::util::Float4& value) {
    const s32 index = push * kVectorsPerPush + vector;
    const s32 stride = static_cast<s32>(block.GetMemberStride(kPushMember) * sizeof(u32));
    nn::util::CopyMemory(block.GetMemberData(kPushMember) + index * stride, &value, sizeof(value));
}

// Test-only, while the world is frozen (DEVIATION(world-freeze)): the push vectors past the count zeroed. A frozen frame
// writes no push (the fluid takes no step), so the block's copies keep the pushes of the frames before the freeze, in
// the order the threads queued them, which the programs do not read (they read the count's) but a comparison of the
// blocks does
void ClearUnusedPushes(const agl::UniformBlock& block, s32 count) {
    OUNCE_DEVIATION(world-freeze);
    const u32 elements = block.GetLayout()->pMembers[kPushMember].count;
    const u32 stride = block.GetMemberStride(kPushMember) * sizeof(u32);
    const u32 first = static_cast<u32>(count) * kVectorsPerPush;
    if (first < elements) std::memset(block.GetMemberData(kPushMember) + first * stride, 0, (elements - first) * stride);
}

void WriteCount(const agl::UniformBlock& block, s32 count) {
    const s32 values[4] = {count, 0, 0, 0};
    nn::util::CopyMemory(block.GetMemberData(kCountMember), values, sizeof(values));
    block.FlushCurrentCopy();
}

/// How strong a push is by its height over the water: 1 near it, falling to 0 a few units away
f32 CalcHeightRatio(const WaterSurfaceRecord& record, f32 pushHeight) {
    constexpr f32 kFade = 3.0f;
    constexpr f32 kFadeBelow = 13.0f;   // without a height of its own the water counts as deep
    constexpr f32 kAboveScale = -2.0f;
    const f32 height = record.centre.y;
    f32 ratio;
    if (record.hasHeight == 1) {
        const f32 above = height - pushHeight;
        ratio = height > pushHeight ? nn::util::math::fma(above, kAboveScale, kFade) : above + kFade;
    } else if (pushHeight < height) {
        ratio = (kFadeBelow - height) + pushHeight;
    } else {
        ratio = (height + kFade) - pushHeight;
    }
    return ratio >= 0.0f ? nn::util::Min(ratio, 1.0f) : 0.0f;
}

}  // namespace

bool WaterPushes::Write(WaterPushQueue& queue) {
    constexpr s32 kMostKept = 128;
    queue.block.FlipCopy();
    queue.turn ^= 1;

    s32 count = 0;
    WaterPush* kept[kMostKept];
    s32 keptCount = 0;
    while (WaterPush* pPush = queue.ring.TakeOldest()) {
        WaterPush& push = *pPush;
        if (push.delay > 0) {
            --push.delay;
        } else {
            WritePushVector(queue.block, count, 0, {push.start.x, push.start.z, push.end.x, push.end.z});
            WritePushVector(queue.block, count, 1,
                            {push.velocity.x, push.velocity.z, CalcHeightRatio(*pRecords, push.start.y), push.strength});
            WritePushVector(queue.block, count, 2, {push.start.y, push.end.y, push.isLine != 0 ? 1.0f : 0.0f, 0.0f});
            ++count;
            if (push.frames < 2) {
                queue.unused.Give(push);
                continue;
            }
            --push.frames;
            push.strength *= push.decay;
        }
        if (keptCount < kMostKept) kept[keptCount++] = &push;
    }
    for (s32 i = 0; i < keptCount; ++i) queue.ring.Push(kept[i]);
    WriteCount(queue.block, count);
    return count > 0;
}

void WaterPushes::Write() {
    bool isPushed = false;
    for (WaterPushQueue& queue : queues) isPushed |= Write(queue);
    flags = (flags & ~Flag_Pushed) | (isPushed ? Flag_Pushed : 0);
}

void WaterPushes::PushWeapon(const nn::util::Float3& start, const nn::util::Float3& end,
                             const nn::util::Float3& velocity, f32 radius) {
    if (isOn != 1) return;
    using Param = WaterSurfaceParam;
    const Param& param = *pParamHolder->pParam;
    const f32 intensity = param.Get(&Param::weaponIntensity, &Param::ownWeaponIntensity);
    const f32 radiusScale = param.Get(&Param::weaponRadius, &Param::ownWeaponRadius);
    const f32 radiusMin = param.Get(&Param::weaponRadiusMin, &Param::ownWeaponRadiusMin);
    const f32 clampedRadius = radius > radiusMin ? radius : radiusMin;
    const s32 frames = param.Get(&Param::weaponFrame, &Param::ownWeaponFrame);
    if (isOn != 1) return;

    WaterPushQueue& queue = queues[0];
    WaterPush* pPush = queue.unused.Take();
    if (pPush == nullptr) return;
    *pPush = {
        .next = 0,
        .start = start,
        .end = end,
        .velocity = {velocity.x * intensity, velocity.y * intensity, velocity.z * intensity},
        .strength = clampedRadius * radiusScale,
        .frames = frames,
        .delay = 0,
        .decay = 1.0f,
        .isLine = 1,
    };
    queue.ring.Push(pPush);
}

void WaterPushes::PushSplash(const nn::util::Float3& pos, const nn::util::Float3& velocity, bool isLine,
                             f32 endX, f32 strength, f32 endZ) {
    constexpr f32 kMaxDistance = 17.0f;
    constexpr f32 kCellsPerUnit = 16.0f;
    if (isOn != 1) return;
    const WaterSurfaceRecord& record = pRecords[0];
    if (nn::util::math::fabs(pos.x - record.centre.x) > kMaxDistance || nn::util::math::fabs(pos.z - record.centre.z) > kMaxDistance) return;

    WaterPushQueue& queue = queues[1];
    WaterPush* pPush = queue.unused.Take();
    if (pPush == nullptr) return;
    *pPush = {
        .next = 1,
        .start = pos,
        .end = {endX, 0.0f, endZ},
        .velocity = {velocity.x * kCellsPerUnit, velocity.y * kCellsPerUnit, velocity.z * kCellsPerUnit},
        .strength = strength,
        .frames = 1,
        .delay = 0,
        .decay = 1.0f,
        .isLine = static_cast<u8>(isLine ? 1 : 0),
    };
    queue.ring.Push(pPush);
}

bool FluidPushQueue::Push(const FluidPush& push) {
    FluidPush* pItem = unused[turn != 0 ? 1 : 0].Take();
    if (pItem == nullptr) return false;
    *pItem = push;
    return rings[turn != 0 ? 1 : 0].Push(pItem);
}

void WriteFluidPushes(EnvFluid& fluid, f32 frameStep) {
    constexpr f32 kCellsPerUnit = 16.0f;
    constexpr u32 kKindCount = 6;
    static_assert(sizeof(FluidPushQueue) == sizeof(FluidForceBlock));
    // (a force block is the block of its queue)
    auto* pQueues = reinterpret_cast<FluidPushQueue*>(reinterpret_cast<u8*>(fluid.forceBlocks) - NN_OFFSETOF(FluidPushQueue, block));
    const auto getQueue = [&](u32 kind) -> FluidPushQueue& {
        return pQueues[kind < kKindCount && kind < EnvFluid::ForceCount ? kind : 0];   // (the last kind is the first's)
    };
    const f32 cells = frameStep * kCellsPerUnit;

    for (u32 i = 0; i < EnvFluid::ForceCount; ++i) {
        FluidPushQueue& queue = pQueues[i];
        queue.block.FlipCopy();
        queue.turn ^= 1;
        PointerRing<FluidPush>& ring = queue.rings[queue.turn != 0 ? 0 : 1];
        s32 count = 0;
        while ((fluid.flags & EnvFluid::Flag_NoStep) == 0) {
            FluidPush* pPush = ring.TakeOldest();
            if (pPush == nullptr) break;
            FluidPush& push = *pPush;
            FluidPushQueue& own = getQueue(push.next);
            FreeItems<FluidPush>& unused = own.unused[own.turn != 0 ? 0 : 1];
            if (push.delay > 0) {
                --push.delay;
                own.Push(push);
            } else {
                WritePushVector(own.block, count, 0, {push.x, push.z, push.unk10, push.unk18});
                WritePushVector(own.block, count, 1, {push.velocityX * cells, push.velocityZ * cells, push.unk28, push.strength});
                WritePushVector(own.block, count, 2, {push.y, push.unk14, push.unk3c, 0.0f});
                ++count;
                const s32 frames = push.frames;
                if (frames > 1) {
                    push.frames = frames - 1;
                    push.strength *= push.decay;
                    own.Push(push);
                }
            }
            unused.Give(push);
        }
        if (ounce::WorldFrozen()) ClearUnusedPushes(queue.block, count);
        WriteCount(queue.block, count);
    }
}

void PushFluidCollider(EnvFluid& fluid, const nn::util::Float3& start, const nn::util::Float3& end,
                       const nn::util::Float3& velocity, bool isLine, f32 radius) {
    constexpr f32 kVelocityScale = 12.0f;
    if (fluid.enabled != 1) return;
    const FluidArea& area = fluid.GetActiveArea();
    auto& queue = *reinterpret_cast<FluidPushQueue*>(reinterpret_cast<u8*>(&fluid.forceBlocks[3]) -
                                                     NN_OFFSETOF(FluidPushQueue, block));
    queue.Push({
        .next = 3,
        .x = start.x,
        .y = start.y,
        .z = start.z,
        .unk10 = end.x,
        .unk14 = end.y,
        .unk18 = end.z,
        .velocityX = velocity.x * kVelocityScale,
        .velocityY = velocity.y * kVelocityScale,
        .velocityZ = velocity.z * kVelocityScale,
        .unk28 = 1.0f,
        .strength = area.atkForceIntensity * radius,
        .frames = static_cast<s32>(area.atkForceFrames),
        .delay = 0,
        .decay = 1.0f,
        .unk3c = isLine ? 1.0f : 0.0f,
    });
}

}  // namespace gsys
