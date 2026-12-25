#include <limits>

#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Acos.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"

namespace gsys {
namespace {

constexpr u32 kMaxCutItems = 0x400;
constexpr u32 kMaxActors = 0x80;
constexpr u32 kMaxPoints = 0x400;
constexpr f32 kKeptCutItems = 128.0f;    // when there are more cut plants, about as many are taken
constexpr f32 kMinSpeed = 9.094947e-14f;

enum Member : s32 {
    Member_ActorCount = 0,
    Member_CutCount = 1,
    Member_Count2 = 2,
    Member_Count3 = 3,
    Member_PointCount = 4,
    Member_Count6 = 6,
    Member_Count8 = 8,
    Member_CutItems = 13,
    Member_Actors = 12,
    Member_Points = 14,
};

// The GPU's records
struct GpuCutItem {
    s32 kind;                     // +0x00
    u32 unk04;
    f32 young;                    // +0x08: FoliageCutItem's
    f32 wither;                   // +0x0c
    nn::util::Float3 position;    // +0x10
    u32 index;                    // +0x1c: of the unit or shoot kind
    nn::util::Float3 direction;   // +0x20
    f32 scaleX;                   // +0x2c: the item's scale, of a shoot kind's width
    nn::util::Float3 normal;      // +0x30
    f32 scaleY;                   // +0x3c: of a shoot kind's height
};
static_assert(sizeof(GpuCutItem) == 0x40);

struct GpuActor {
    u32 id;                       // +0x00
    u32 part;
    u32 unk08;
    u32 flags;                    // +0x0c: bits 0..29 the kind
    nn::util::Float3 position;    // +0x10
    u32 unk1c;
    nn::util::Float3 velocity;    // +0x20
    u32 unk2c;
};
static_assert(sizeof(GpuActor) == 0x30);

struct GpuPoint {
    u32 unk00;
    u32 unk04;
    u32 unk08;
    u32 unk0c;
    nn::util::Float3 position;    // +0x10
    u32 unk1c;
    nn::util::Float3 unk20;       // +0x20
    u32 unk2c;
};
static_assert(sizeof(GpuPoint) == 0x30);

template <typename T>
T ReadElement(const agl::ShaderStorageBlock& block, s32 member, u32 index) {
    T value;
    nn::util::CopyMemory(&value, block.GetMemberAddress(member) + index * sizeof(T), sizeof(T));
    return value;
}

u32 ReadCounter(const agl::ShaderStorageBlock& block, s32 member) {
    return ReadElement<u32>(block, member, 0);
}

u32 MakeActorKey(const GpuActor& actor) {
    constexpr u32 kKindMask = 0x3fffffff;
    constexpr u32 kUnnumberedKind = 5;
    u32 key = actor.id << 8;
    if ((actor.flags & kKindMask) != kUnnumberedKind) {
        key = (actor.id << 9) | (actor.flags << 5) | ((actor.flags >> 30) << 31);
    }
    key |= actor.part;
    return key != 0 ? key : 0xffffffffu;
}

f32 Length(const nn::util::Float3& v) {
    return nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.y, v.y, v.x * v.x)));
}

/// Makes a vector one long and returns its length; a short one becomes zero.
f32 Normalize(nn::util::Float3* v) {
    const f32 length = Length(*v);
    if (length <= kMinSpeed) {
        *v = {};
        return 0.0f;
    }
    f32 result = length;
    f32 scale = 1.0f / length;
    if (length == std::numeric_limits<f32>::infinity()) {
        constexpr f32 kDown = 3.1298223e-20f;
        constexpr f32 kUp = 3.1950695e+19f;
        *v = {v->x * kDown, v->y * kDown, v->z * kDown};
        const f32 smallLength = Length(*v);
        result = smallLength * kUp;
        scale = 1.0f / smallLength;
    }
    *v = {scale * v->x, scale * v->y, scale * v->z};
    return result;
}

/// How an actor moved since the last frame.
void Compare(FoliageActorRecord* pActor, const FoliageActorRecord& last) {
    pActor->age = last.age + 1;
    pActor->movement = {pActor->position.x - last.position.x, pActor->position.y - last.position.y,
                        pActor->position.z - last.position.z};
    if (nn::util::math::isnan(pActor->movement.x)) pActor->movement = {};
    const f32 dot = nn::util::math::fma(last.direction.z, pActor->direction.z,
                             nn::util::math::fma(last.direction.y, pActor->direction.y, last.direction.x * pActor->direction.x));
    pActor->turn = nn::util::Acos(dot < -1.0f ? -1.0f : nn::util::Min(dot, 1.0f));
    if (nn::util::math::isnan(pActor->turn)) pActor->turn = 0.0f;
    pActor->speedChange = pActor->speed - last.speed;
    if (nn::util::math::isnan(pActor->speedChange)) pActor->speedChange = 0.0f;
}

}  // namespace

s32 FoliageKeyTable::Find(u32 key) const {
    if (capacity == 0) return NotFound;
    const u32 first = key % capacity;
    u32 at = first;
    do {
        const Slot& slot = pSlots[at];
        if (slot.key == key) return slot.index;
        if (slot.key == 0) break;
        at = at + 1 < capacity ? at + 1 : 0;
    } while (at != first);
    return NotFound;
}

void FoliageKeyTable::Clear() {
    for (u32 i = 0; i < capacity; i++) pSlots[i].key = 0;
    count = 0;
}

void FoliageKeyTable::Insert(u32 key, s32 index) {
    const u32 first = key % capacity;
    u32 at = first;
    do {
        Slot& slot = pSlots[at];
        if (slot.key == 0) {
            slot.key = key;
            slot.index = index;
            count++;
            return;
        }
        if (slot.key == key) return;
        at = at + 1 < capacity ? at + 1 : 0;
    } while (at != first);
}

void FoliageGatherList::ReadCounters() {
    const agl::ShaderStorageBlock& block = blocks.GetCurrentBlock();
    actorCount = ReadCounter(block, Member_ActorCount);
    unk44 = ReadCounter(block, Member_Count2);
    unk48 = ReadCounter(block, Member_Count3);
    for (s32 i = 0; i < 2; i++) unk50[i] = ReadCounter(block, Member_Count6 + i);
    for (s32 i = 0; i < 4; i++) triangleCounts[i] = ReadCounter(block, Member_Count8 + i);
}

void FoliageGatherList::ReadCutItems(const VegetationManager& manager, sead::Random& random) {
    const agl::ShaderStorageBlock& block = blocks.GetCurrentBlock();
    cutCount = ReadCounter(block, Member_CutCount);
    pointCount = ReadCounter(block, Member_PointCount);
    cutItemCount = 0;

    const u32 count = nn::util::Min(cutCount, kMaxCutItems);
    const f32 chance = kKeptCutItems / static_cast<f32>(count);
    for (u32 i = 0; i < count; i++) {
        const GpuCutItem gpu = ReadElement<GpuCutItem>(block, Member_CutItems, i);
        FoliageCutItem item;
        item.kind = gpu.kind;
        item.scale.x = gpu.scaleX;
        item.scale.y = gpu.scaleY;
        if (gpu.kind == 1 || gpu.kind == 2) {
            const FoliageShootKind& kind = manager.pShootKinds[gpu.index < manager.shootKindCount ? gpu.index : 0u];
            item.textureIndex = kind.texture;
            item.scale.x = kind.width * gpu.scaleX;
            item.scale.y = kind.height * gpu.scaleY;
            item.kind = kind.shapeType != 0 ? 2 : 1;
        } else if (gpu.kind == 0) {
            item.unitKind = gpu.index;
            item.textureIndex = manager.pUnitKinds[gpu.index < manager.unitKindCount ? gpu.index : 0u].leafTexture;
        }
        if (chance < 1.0f && !(chance >= random.GetF32())) continue;

        item.unk04 = gpu.unk04 & 3u;
        item.young = gpu.young;
        item.wither = gpu.wither;
        item.position = gpu.position;
        item.direction = gpu.direction;
        item.normal = gpu.normal;
        const FoliageCutItemBuffer& buffer = cutItems[cutItemBuffer < 2 ? cutItemBuffer : 0u];
        buffer.pItems[static_cast<s32>(cutItemCount < buffer.capacity ? cutItemCount : 0u)] = item;
        cutItemCount++;
    }
    cutItemCounts[cutItemBuffer < 2 ? cutItemBuffer : 0u] = cutItemCount;
}

void FoliageGatherList::ReadActors() {
    const agl::ShaderStorageBlock& block = blocks.GetCurrentBlock();
    const FoliageRecordPool<FoliageActorRecord>& last = actors[actorBuffer < 2 ? 1u - actorBuffer : 0u];
    FoliageRecordPool<FoliageActorRecord>& pool = actors[actorBuffer < 2 ? actorBuffer : 0u];

    for (u32 i = 0; i < kMaxActors && i < actorCount; i++) {
        const GpuActor gpu = ReadElement<GpuActor>(block, Member_Actors, i);
        if (nn::util::math::isnan(gpu.velocity.x) || nn::util::math::isnan(gpu.velocity.y) || nn::util::math::isnan(gpu.velocity.z)) continue;
        if (pool.count >= pool.capacity) continue;

        FoliageActorRecord* pActor = pool.Alloc();
        pActor->flags = static_cast<FoliageActorRecordFlag>(gpu.flags >> 31 | (gpu.flags >> 30 & 1u) << 1 |
                                                            (gpu.flags >> 29 & 1u) << 2);
        pActor->kind = gpu.flags & 0xffu;
        pActor->key = MakeActorKey(gpu);
        pActor->unk0c = gpu.unk08;
        pActor->unk10 = gpu.unk2c;
        pActor->unk14 = gpu.unk1c;
        pActor->position = gpu.position;
        pActor->age = 0;
        pActor->direction = gpu.velocity;
        pActor->speed = Normalize(&pActor->direction);
        pActor->movement.x = std::numeric_limits<f32>::quiet_NaN();
        pActor->turn = std::numeric_limits<f32>::quiet_NaN();
        pActor->speedChange = std::numeric_limits<f32>::quiet_NaN();

        const s32 index = actorKeys.Find(pActor->key);
        if (index >= 0 && index < last.count && last.ppItems[index] != nullptr) Compare(pActor, *last.ppItems[index]);
    }

    actorKeys.Clear();
    for (s32 i = 0; i < pool.count; i++) {
        if (pool.ppItems[i]->key != 0) actorKeys.Insert(pool.ppItems[i]->key, i);
    }
}

void FoliageGatherList::ReadPoints() {
    pointBuffer = 1u - pointBuffer;
    FoliageRecordPool<FoliageGatherPoint>& pool = points[pointBuffer < 2 ? pointBuffer : 0u];
    pool.FreeAll();

    const agl::ShaderStorageBlock& block = blocks.GetCurrentBlock();
    for (u32 i = 0; i < kMaxPoints && i < pointCount; i++) {
        if (pool.count >= pool.capacity) return;
        const GpuPoint gpu = ReadElement<GpuPoint>(block, Member_Points, i);
        FoliageGatherPoint* pPoint = pool.Alloc();
        pPoint->position = gpu.position;
        pPoint->unk0c = gpu.unk1c;
        pPoint->unk10 = gpu.unk20;
        pPoint->unk1c = gpu.unk04;
        pPoint->unk20 = gpu.unk08;
        pPoint->unk24 = gpu.unk2c;
    }
}

void FoliageGatherList::ReadBack(const FoliageSystem& system, sead::Random& random) {
    const bool isOff = NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::GatherOff);
    SwapBuffer();
    ReadCounters();
    if (kind == 1) ReadCutItems(*system.pManager, random);
    ClearCounters();
    blocks.GetCurrentBlock().FlushCurrentCopy();

    actorBuffer = 1u - actorBuffer;
    actors[actorBuffer < 2 ? actorBuffer : 0u].FreeAll();
    if (isOff) {
        actorKeys.Clear();
        return;
    }
    ReadActors();
    ReadPoints();
}

}  // namespace gsys
