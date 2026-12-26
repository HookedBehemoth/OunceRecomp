// Which placements are displayed by a pre-actor and which have a real actor
#include "game/game_ActorJudge.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

#include <bit>
#include <cstring>
#include <limits>

namespace game {

namespace {

constexpr f32 kOtherPointMargin = 40.0f;
constexpr s32 kPlayerPoint = 0;
constexpr s32 kSkippedPoint = 1;   // neither judge reads it

/// The engine's "no value" marks a float with this NaN.
bool HasValue(f32 value) {
    return std::bit_cast<u32>(value) != 0x7fc00000u;
}

f32 MaxComponent(const nn::util::Float3& v) {
    const f32 yz = v.y > v.z ? v.y : v.z;
    const f32 xz = v.x > v.z ? v.x : v.z;
    return v.x > v.y ? xz : yz;
}

f32 Length(const nn::util::Float3& v) {
    return nn::util::math::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

f32 Max(f32 a, f32 b) {
    return a > b ? a : b;
}

template <typename E>
E SetFlags(E& flags, E bits) {
    return nn::os::AtomicRef<E>(flags).fetch_or(bits);
}

template <typename E>
E ClearFlags(E& flags, E bits) {
    return nn::os::AtomicRef<E>(flags).fetch_and(~bits);
}

bool IsHiddenInWorldMode(const ActorInfo* pInfo) {
    u32 mode = GetWorldMode();
    if (mode == 2) mode = 0;
    if (pInfo == nullptr || pInfo->pParam == nullptr || mode > 1) return false;
    return (pInfo->pParam->hiddenModes >> mode & 1u) != 0;
}

/// Placements whose radius the engine changes by hand
f32 GetPlacementRadiusOffset(const ActorSlot& slot) {
    switch (slot.hash) {
        case 0x91d23958400ff1b9:
        case 0xb3b35910830a7a39:
            return -2000.0f;
        case 0x084605cd93612695:
        case 0x39d722343a4a5761:
            return 220.0f;
        case 0x3d26c2653580ccd7:
            return 100.0f;
        case 0xbdc498f0b697e4fd:
        case 0xd96d392bfe06391f:
        case 0xe13465e8025641b1:
        case 0xeed3f3ccb08202ab:
        case 0x297d1f5578fa3632:
        case 0x38948616355060a4:
        case 0x6df24fd8024a31a9:
        case 0x6e921180739f3878:
            return 120.0f;
        default:
            break;
    }
    if ((slot.radiusFlags & ActorSlot::Radius_NearOffset) == 0) return 0.0f;
    return slot.hash == 0x37ecab662853c6c8 ? 70.0f : 50.0f;
}

/// The slots the stack links do not hide
bool IgnoresStackLinks(const ActorSlot& slot) {
    if (NN_UTIL_HAS_ANY(slot.flags, ActorSlotFlag::NoStackLink)) return true;
    if (NN_UTIL_HAS_ANY(slot.pInfo->flags, ActorInfoFlag::FarActor | ActorInfoFlag::NotTurnToActor)) return true;
    if ((slot.stateFlags & ActorSlotState::CollectMask) == ActorSlotState::CollectValue) return true;
    if (NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::Unk19) && !NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::Placed)) return true;
    return NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::Unk22);
}

/// True when every placement it is stacked on is present; remembers when it has no stack link.
bool AreStackTargetsPresent(ActorSlot& slot) {
    const ActorLinkTable& table = GetActorLinkTable();
    bool isPresent = true;
    bool hasStackLink = false;
    u32 index = slot.firstLink;
    while (index != ActorLink::None) {
        const ActorLink& link = table.pLinks[static_cast<s32>(index)];
        if (isPresent && std::strcmp(link.pName, "StackInfo") == 0) {
            hasStackLink = true;
            const ActorSlot* pTarget = link.pTarget;
            if (pTarget != nullptr &&
                (NN_UTIL_HAS_ANY(pTarget->stateFlags, ActorSlotState::HiddenMask | ActorSlotState::NotTurnToActor) ||
                 NN_UTIL_HAS_ANY(pTarget->flags, ActorSlotFlag::Unk8))) {
                isPresent = false;
            }
        }
        if (link.next == ActorLink::None) break;
        index = link.next;
        if (table.pLinks[index < table.count ? index : 0].pSource != link.pSource) break;
    }
    if (hasStackLink) {
        ClearFlags(slot.flags, ActorSlotFlag::NoStackLink);
    } else {
        SetFlags(slot.flags, ActorSlotFlag::NoStackLink);
    }
    return isPresent;
}

/// The condition of the placement that refers to this one
void UpdateReferringCondition(const ActorSlot& slot) {
    const ActorLinkTable& table = GetActorLinkTable();
    u32 index = slot.firstLinkTo;
    while (index != ActorLink::None) {
        const ActorLink& link = table.pLinks[static_cast<s32>(index)];
        if (std::strcmp(link.pName, "Reference") == 0) {
            if (link.pSource != nullptr && link.pSource->conditionHash != 0) UpdateActorCondition(*link.pSource);
            return;
        }
        index = link.nextTo & 0x7fffffffu;
    }
}

}  // namespace

bool TestActorPointDistance(f32 radius, const nn::util::Float3& point, const nn::util::Float3& position,
                            ActorDistanceType type) {
    const f32 x = point.x - position.x;
    const f32 y = point.y - position.y;
    const f32 z = point.z - position.z;
    switch (type) {
        case ActorDistanceType::kCylinder:
            return x * x + z * z <= radius * radius;
        case ActorDistanceType::kManhattan:
            return nn::util::math::fabs(x) + nn::util::math::fabs(y) + nn::util::math::fabs(z) <= radius;
        case ActorDistanceType::kManhattanXZ:
            return nn::util::math::fabs(x) + nn::util::math::fabs(z) <= radius;
        case ActorDistanceType::kChebyshev:
            return MaxComponent({nn::util::math::fabs(x), nn::util::math::fabs(y), nn::util::math::fabs(z)}) <= radius;
        case ActorDistanceType::kChebyshevXZ:
            return Max(nn::util::math::fabs(x), nn::util::math::fabs(z)) <= radius;
        default:
            return x * x + y * y + z * z <= radius * radius;
    }
}

f32 ScaleActorRadius(f32 radius, const nn::util::Float3& scale, const ActorSlot& slot) {
    const ActorInfo& info = *slot.pInfo;
    if (NN_UTIL_HAS_ANY(info.flags, ActorInfoFlag::PlacementScaleType)) {
        const u32 type = slot.radiusFlags >> ActorSlot::ScaleTypeShift & 7u;
        if (type == 0) return radius + MaxComponent(scale);
        if (type == 1) return radius + Length(scale);
    }
    if (info.pRow == nullptr) return radius * MaxComponent(scale);
    const f32 largest = MaxComponent(scale);
    switch (info.pRow->applyScaleType) {
        case ActorScaleType::kMultiplyMax100:
            return radius * (largest <= 100.0f ? largest : 100.0f);
        case ActorScaleType::kMultiplyMax10:
            return radius * (largest <= 10.0f ? largest : 10.0f);
        case ActorScaleType::kMultiplyMax2:
            return radius * (largest <= 2.0f ? largest : 2.0f);
        case ActorScaleType::kMultiplyLength:
            return radius * Length(scale);
        case ActorScaleType::kAddMax:
            return radius + largest;
        case ActorScaleType::kAddLength:
            return radius + Length(scale);
        case ActorScaleType::kAddXY:
            return radius + scale.x + scale.y;
        case ActorScaleType::kNone:
            return radius;
        default:
            return radius * largest;
    }
}

void UpdateActorCondition(ActorSlot& slot) {
    const GameData& gameData = GetGameData();
    bool value;
    const bool isFound = NN_UTIL_HAS_ANY(slot.flags, ActorSlotFlag::ConditionIsExpression)
                             ? gameData.EvaluateExpression(&value, slot.conditionHash)
                             : gameData.GetBool(&value, slot.conditionHash);
    if (!isFound) return;

    const bool isInverted = NN_UTIL_HAS_ANY(slot.flags, ActorSlotFlag::ConditionInverted);
    if (value != isInverted) {
        const ActorSlotState old = ClearFlags(slot.stateFlags, ActorSlotState::ConditionHidden);
        if (!NN_UTIL_HAS_ANY(old, ActorSlotState::ConditionHidden)) return;
        if ((old & ActorSlotState::HiddenMask) == ActorSlotState::ConditionHidden) NotifyActorShown(slot);
        ResetActorState(slot, 0);
    } else {
        const ActorSlotState old = SetFlags(slot.stateFlags, ActorSlotState::ConditionHidden);
        if (!NN_UTIL_HAS_ANY(old, ActorSlotState::HiddenMask)) NotifyActorHidden(slot);
    }
}

void BindPreActor(ActorSlot& slot, const ActorInfo* pInfo, PreActorRenderInfo* pRenderInfo) {
    if (pInfo == nullptr) return;
    slot.pInfo = pInfo;
    slot.pRenderInfo = pRenderInfo;
    nn::os::AtomicRef<u16> flags94(slot.flags94);
    u16 old = flags94.load();
    while (!flags94.compare_exchange_weak(old, static_cast<u16>((old & 0xfffc) | pInfo->hasLoadRadius))) {
    }

    bool isPreActor;
    if (NN_UTIL_HAS_ANY(pInfo->flags, ActorInfoFlag::PreActorAlways)) {
        isPreActor = NN_UTIL_HAS_ANY(pInfo->flags, ActorInfoFlag::UsePreActorRenderer);
    } else {
        const ActorInfoRow* pRow = pInfo->pRow;
        const bool hasModel = *pInfo->pModelProjectName != '\0' || (pRow != nullptr && (*pRow->pElinkUserName != '\0' || *pRow->pSlinkUserName != '\0'));
        isPreActor = NN_UTIL_HAS_ANY(pInfo->flags, ActorInfoFlag::UsePreActorRenderer) && hasModel &&
                     NN_UTIL_HAS_ANY(pRenderInfo->flags, PreActorRenderInfoFlag::Drawable);
    }
    if (isPreActor) {
        SetFlags(slot.stateFlags, ActorSlotState::PreActor);
    } else {
        ClearFlags(slot.stateFlags, ActorSlotState::PreActor);
    }
    if (NN_UTIL_HAS_ANY(pInfo->flags, ActorInfoFlag::NotTurnToActor)) {
        SetFlags(slot.stateFlags, ActorSlotState::NotTurnToActor);
    } else {
        ClearFlags(slot.stateFlags, ActorSlotState::NotTurnToActor);
    }
    if (NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::PreActor)) SetFlags(slot.stateFlags, ActorSlotState::Placed);
}

void ActorJudgePoints::Set(const nn::util::Float3& position, s32 index) {
    if (index >= Count) return;
    const u32 bit = 1u << index;
    const bool isSecond = (current & bit) != 0;
    const u32 copy = static_cast<u32>(2 * index + (isSecond ? 0 : 1));
    nn::util::Float3& point = points[copy < 2 * Count ? copy : 0];
    point = position;
    if (!HasValue(position.x)) point = {0.0f, 0.0f, 0.0f};
    nn::os::AtomicRef<u32> bits(current);
    if (isSecond) {
        bits.fetch_and(~bit);
    } else {
        bits.fetch_or(bit);
    }
}

bool ActorJudgePoints::Get(nn::util::Float3* pOut, s32 index) const {
    if (index >= Count) return false;
    const u32 copy = static_cast<u32>(2 * index) + (current >> index & 1u);
    const nn::util::Float3& point = points[copy < 2 * Count ? copy : 0];
    if (!HasValue(point.x)) return false;
    *pOut = point;
    return true;
}

bool ActorHideBoxes::Contains(const nn::util::Float3& position) {
    nn::os::LockMutex(&mutex);
    bool isInside = false;
    for (s32 i = 0; i < count && !isInside; ++i) {
        const s32 index = first + i;
        const auto& m = ppBoxes[index >= capacity ? index - capacity : index]->m;
        isInside = true;
        for (s32 row = 0; row < 3 && isInside; ++row) {
            const f32 value = m[row][0] * position.x + m[row][1] * position.y + m[row][2] * position.z + m[row][3];
            isInside = nn::util::math::fabs(value) <= 0.5f;
        }
    }
    nn::os::UnlockMutex(&mutex);
    return isInside;
}

const GameDataStruct* GameData::FindStruct(u32 nameHash) const {
    const GameDataNameTable::Entry* pEntry = structNames.Find(nameHash);
    return pEntry != nullptr ? &pStructs[pEntry->index < structCount ? pEntry->index : 0] : nullptr;
}

const ActorSaveEntry* GameData::FindSaveEntry(u64 hash) const {
    if (saveEntryCount == 0) return nullptr;
    s32 low = 0;
    s32 high = static_cast<s32>(saveEntryCount) - 1;
    while (low < high) {
        const s32 middle = (low + high) / 2;
        if (pSaveEntries[middle].hash == hash) return &pSaveEntries[middle];
        if (pSaveEntries[middle].hash < hash) {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return pSaveEntries[low].hash == hash ? &pSaveEntries[low] : nullptr;
}

bool ActorJudge::JudgePresenceDistance(const ActorSlot& slot, const nn::util::Float3& position, bool testArea,
                                       f32 radiusMargin) const {
    const ActorInfo& info = *slot.pInfo;
    if (testArea && !NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::Unk22) && !NN_UTIL_HAS_ANY(info.flags, ActorInfoFlag::NoAreaTest) &&
        IsActorAreaExcluded(position, slot.hash)) {
        return false;
    }

    f32 radius = -1.0f;
    ActorDistanceType type = ActorDistanceType::kSphere;
    if (const ActorInfoRow* pRow = info.pRow) {
        radius = pRow->displayRadius;
        type = pRow->displayRadiusDistanceType;
        if ((slot.radiusFlags & ActorSlot::Radius_DisplayOnly) == 0) {
            const bool hasCreateRadius = pRow->createRadiusOffset >= 0.0f && pRow->calcRadius >= 0.0f;
            const f32 createRadius = hasCreateRadius ? pRow->createRadiusOffset + pRow->calcRadius : -1.0f;
            if (NN_UTIL_HAS_ANY(info.flags, ActorInfoFlag::UsePreActorRenderer)) {
                radius = createRadius;
                type = pRow->calcRadiusDistanceType;
            } else {
                radius += Max(createRadius - pRow->calcRadius, 0.0f);
            }
        }
    }

    f32 up = 0.0f;
    f32 down = 0.0f;
    if (info.pParam != nullptr) {
        up = down = info.pParam->verticalRange;
        if (NN_UTIL_HAS_ANY(info.flags, ActorInfoFlag::RangeBelow)) {
            up *= 2.0f / 3.0f;
            down *= 4.0f / 3.0f;
        } else if (NN_UTIL_HAS_ANY(info.flags, ActorInfoFlag::RangeAbove)) {
            up *= 4.0f / 3.0f;
            down *= 2.0f / 3.0f;
        }
    }

    if (radius < 0.0f) return true;
    radius = ScaleActorRadius(radius, slot.scale, slot);
    const bool isFar = (slot.radiusFlags & ActorSlot::Radius_FarOffset) != 0 && (flags & Flag_FarOffset) != 0;
    radius += radiusMargin + (isFar ? -250.0f : GetPlacementRadiusOffset(slot));
    if (HasValue(slot.radiusOffset)) radius += slot.radiusOffset;
    radius = Max(radius, 0.0f);

    for (s32 i = 0; i < ActorJudgePoints::Count; ++i) {
        if (i == kSkippedPoint) continue;
        nn::util::Float3 point;
        if (!points.Get(&point, i)) continue;
        const f32 pointRadius = i == kPlayerPoint ? radius : radius + kOtherPointMargin;
        if (!TestActorPointDistance(pointRadius, point, position, type)) continue;
        if (up > 0.0f && !(point.y <= position.y + up)) continue;
        if (down > 0.0f && !(point.y >= position.y - down)) continue;
        return true;
    }
    return false;
}

bool ActorJudge::JudgePresence(ActorSlot& slot) {
    if (IsHiddenInWorldMode(slot.pInfo)) return false;
    if (NN_UTIL_HAS_ANY(slot.flags, ActorSlotFlag::HasCondition)) {
        if (slot.conditionHash != 0) UpdateActorCondition(slot);
        if (NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::ConditionHidden)) return false;
    }
    if (NN_UTIL_HAS_ANY(slot.flags, ActorSlotFlag::InSaveTable) && slot.hash != 0) {
        const ActorSaveEntry* pEntry = GetGameData().FindSaveEntry(slot.hash);
        if (pEntry != nullptr && pEntry->isHidden == 1) {
            const ActorSlotState old = SetFlags(slot.stateFlags, ActorSlotState::SaveHidden);
            if (!NN_UTIL_HAS_ANY(old, ActorSlotState::HiddenMask)) NotifyActorHidden(slot);
            return false;
        }
    }
    if (isDisabled == 1) {
        const ActorInfoFlag infoFlags = slot.pInfo->flags;
        if (NN_UTIL_HAS_ANY(infoFlags, ActorInfoFlag::FarActor)) return false;
        return (infoFlags & (ActorInfoFlag::NotTurnToActor | ActorInfoFlag::UsePreActorRenderer)) != ActorInfoFlag::NotTurnToActor;
    }
    if (NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::Unk23 | ActorSlotState::Unk2)) return true;
    return JudgePresenceDistance(slot, slot.position, false, 0.0f);
}

bool ActorJudge::JudgeLoadOwn(ActorSlot& slot) {
    if (NN_UTIL_HAS_ANY(slot.flags, ActorSlotFlag::HasCondition)) {
        if (slot.conditionHash != 0) UpdateActorCondition(slot);
        if (NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::ConditionHidden)) return false;
    }
    const ActorInfoRow* pRow = slot.pInfo->pRow;
    if (pRow == nullptr || pRow->loadRadius < 0.0f) return true;
    f32 radius = ScaleActorRadius(pRow->loadRadius, slot.scale, slot);
    if (HasValue(slot.radiusOffset)) radius += slot.radiusOffset;
    for (s32 i = 0; i < ActorJudgePoints::Count; ++i) {
        if (i == kSkippedPoint) continue;
        nn::util::Float3 point;
        if (points.Get(&point, i) &&
            TestActorPointDistance(radius, point, slot.position, pRow->loadRadiusDistanceType)) {
            return true;
        }
    }
    return false;
}

f32 ActorJudge::GetLoadDistanceOwn(const ActorSlot& slot) const {
    if ((slot.radiusFlags & ActorSlot::Radius_LoadDistanceZero) != 0) return 0.0f;
    f32 nearest = std::numeric_limits<f32>::max();
    for (s32 i = 0; i < ActorJudgePoints::Count; ++i) {
        if (i == kSkippedPoint) continue;
        nn::util::Float3 point;
        if (!points.Get(&point, i)) continue;
        const f32 distance = nn::util::math::fabs(point.x - slot.position.x) + nn::util::math::fabs(point.z - slot.position.z);
        nearest = nn::util::Min(nearest, distance);
    }
    return nearest;
}

bool ActorJudge::JudgeDisplay(ActorSlot& slot) {
    if ((slot.radiusFlags & ActorSlot::Radius_DisplayOnly) != 0) return false;
    if (IsHiddenInWorldMode(slot.pInfo)) return false;
    if (slot.conditionHash != 0) UpdateActorCondition(slot);
    if (NN_UTIL_HAS_ANY(slot.flags, ActorSlotFlag::HasCondition) &&
        NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::ConditionHidden)) {
        return false;
    }
    PrecomputedCulling& culling = *GetPrecomputedCulling();
    if (culling.IsHidden(slot.hash)) return false;

    if (NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::Unk15)) {
        return IgnoresStackLinks(slot) || AreStackTargetsPresent(slot);
    }
    if (NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::HiddenByReference) &&
        NN_UTIL_HAS_ANY(slot.pInfo->flags, ActorInfoFlag::FarActor)) {
        UpdateReferringCondition(slot);
    }
    if (pHideBoxes != nullptr && !IsEventRunning() &&
        (culling.listFlags & PrecomputedCulling::ListFlag_On) != 0 && pHideBoxes->Contains(slot.position)) {
        return false;
    }
    if (!IgnoresStackLinks(slot) && !AreStackTargetsPresent(slot)) return false;

    const ActorInfoRow* pRow = slot.pInfo->pRow;
    if (pRow == nullptr || pRow->displayRadius < 0.0f) return true;
    f32 radius = ScaleActorRadius(pRow->displayRadius, slot.scale, slot);
    if (HasValue(slot.radiusOffset)) radius += slot.radiusOffset;
    for (s32 i = 0; i < ActorJudgePoints::Count; ++i) {
        if (i == kSkippedPoint) continue;
        nn::util::Float3 point;
        if (points.Get(&point, i) &&
            TestActorPointDistance(radius, point, slot.position, pRow->displayRadiusDistanceType)) {
            return true;
        }
    }
    return false;
}

}  // namespace game
