#include "gsys/gsys_PushQueues.h"

#include <algorithm>
#include <cmath>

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
        ratio = height > pushHeight ? std::fma(above, kAboveScale, kFade) : above + kFade;
    } else if (pushHeight < height) {
        ratio = (kFadeBelow - height) + pushHeight;
    } else {
        ratio = (height + kFade) - pushHeight;
    }
    return ratio >= 0.0f ? std::min(ratio, 1.0f) : 0.0f;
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
            WritePushVector(queue.block, count, 0, {push.x, push.unk0c.x, push.unk0c.y, push.unk18});
            WritePushVector(queue.block, count, 1, {push.unk1c, push.unk24, CalcHeightRatio(*pRecords, push.y), push.strength});
            WritePushVector(queue.block, count, 2, {push.y, push.unk14, push.unk38 != 0 ? 1.0f : 0.0f, 0.0f});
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
                WritePushVector(own.block, count, 0, {push.x, push.unk0c.x, push.unk0c.y, push.unk18});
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
        WriteCount(queue.block, count);
    }
}

}  // namespace gsys
