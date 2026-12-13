#include "game/game_ActorModelUnits.h"

#include <cmath>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "game/game_PreActorRenderer.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/os/os_Atomic.h"

namespace game {
namespace {

// The unit's flags (ActorUnitFlag) as the integers this step's arithmetic is on: the step copies and shifts bits of
// the word, and its typed form (the enum's operators) does not compile to the same code
namespace UnitFlag {
constexpr u64 QueryVisible = static_cast<u64>(ActorUnitFlag::QueryVisible);
constexpr u64 SlimMargin = static_cast<u64>(ActorUnitFlag::SlimMargin);
constexpr u64 QueryEachFrame = static_cast<u64>(ActorUnitFlag::QueryEachFrame);
constexpr u64 Shown = static_cast<u64>(ActorUnitFlag::Shown);
constexpr u64 Moves = static_cast<u64>(ActorUnitFlag::Moves);
constexpr u64 MovesWithModel = static_cast<u64>(ActorUnitFlag::MovesWithModel);
constexpr u64 SlotsPending = static_cast<u64>(ActorUnitFlag::SlotsPending);
constexpr u64 LitBodies = static_cast<u64>(ActorUnitFlag::LitBodies);
constexpr u64 NoMotionTest = static_cast<u64>(ActorUnitFlag::NoMotionTest);
constexpr u64 Ranked = static_cast<u64>(ActorUnitFlag::Ranked);
constexpr u64 MotionStill = static_cast<u64>(ActorUnitFlag::MotionStill);
constexpr u64 MotionLit = static_cast<u64>(ActorUnitFlag::MotionLit);
constexpr u64 MotionTested = static_cast<u64>(ActorUnitFlag::MotionTested);
constexpr u64 MotionMask = static_cast<u64>(ActorUnitFlag::MotionMask);
constexpr u64 Moved = static_cast<u64>(ActorUnitFlag::Moved);
constexpr u64 NoMoveTest = static_cast<u64>(ActorUnitFlag::NoMoveTest);
constexpr u64 RootKeeps = static_cast<u64>(ActorUnitFlag::RootKeeps);
constexpr u64 NoDistanceLod = static_cast<u64>(ActorUnitFlag::NoDistanceLod);
constexpr u64 HiddenA = static_cast<u64>(ActorUnitFlag::HiddenA);
constexpr u64 HiddenB = static_cast<u64>(ActorUnitFlag::HiddenB);
constexpr u64 HiddenMask = static_cast<u64>(ActorUnitFlag::HiddenMask);
constexpr u64 ForceHidden = static_cast<u64>(ActorUnitFlag::ForceHidden);
constexpr u64 HiddenFar = static_cast<u64>(ActorUnitFlag::HiddenFar);
constexpr u64 Stepped = static_cast<u64>(ActorUnitFlag::Stepped);
constexpr u64 HasModel = static_cast<u64>(ActorUnitFlag::HasModel);
constexpr u64 AlwaysShown = static_cast<u64>(ActorUnitFlag::AlwaysShown);
constexpr u64 LodOneA = static_cast<u64>(ActorUnitFlag::LodOneA);
constexpr u64 LodOneB = static_cast<u64>(ActorUnitFlag::LodOneB);
constexpr u64 NoCullDistance = static_cast<u64>(ActorUnitFlag::NoCullDistance);
constexpr u64 LodZero = static_cast<u64>(ActorUnitFlag::LodZero);
constexpr u64 ShownByLink = static_cast<u64>(ActorUnitFlag::ShownByLink);
constexpr u64 AllAttachments = static_cast<u64>(ActorUnitFlag::AllAttachments);
constexpr u64 LodHeld = static_cast<u64>(ActorUnitFlag::LodHeld);
constexpr u64 TimeReset = static_cast<u64>(ActorUnitFlag::TimeReset);
constexpr u64 TimeFrozen = static_cast<u64>(ActorUnitFlag::TimeFrozen);
constexpr u64 LodSameAsExtra = static_cast<u64>(ActorUnitFlag::LodSameAsExtra);
constexpr u64 LodDirty = static_cast<u64>(ActorUnitFlag::LodDirty);
constexpr u64 LodSet = static_cast<u64>(ActorUnitFlag::LodSet);
constexpr u64 LodBits = static_cast<u64>(ActorUnitFlag::LodBits);
constexpr u64 RequestPending = static_cast<u64>(ActorUnitFlag::RequestPending);
constexpr u64 QueryPhase = static_cast<u64>(ActorUnitFlag::QueryPhase);
constexpr u64 ShownMade = static_cast<u64>(ActorUnitFlag::ShownMade);
}  // namespace UnitFlag

constexpr u16 Wants_InfluencesActor = static_cast<u16>(ActorUnitWant::InfluencesActor);
constexpr u16 Wants_LodWait = static_cast<u16>(ActorUnitWant::LodWait);
constexpr u32 ActorFlag_LodWait = 1u << 13;
constexpr u32 ActorFlag_LodHold = 1u << 12;
constexpr u32 ActorFlag_Influences = 1u << 24;
constexpr u32 ActorFlag_LinksOff = 1u << 25;

constexpr u32 kUnsetBits = 0x7fc00000;   // the game's "none" (a quiet NaN compared by its bits)
bool IsUnset(f32 value) { return __builtin_bit_cast(u32, value) == kUnsetBits; }
f32 Unset() { return __builtin_bit_cast(f32, kUnsetBits); }
constexpr f32 kMaxFloat = 3.4028235e+38f;
constexpr f32 kLinearStill = 0.03f;
constexpr f32 kAngularStill = 0.005f;
constexpr f32 kMatrixStill = 0.01f;
constexpr f32 kCoverStill = 0.05f;

const ActorModelUnitParam* GetParam(const ActorModelUnitA& unit) {
    return unit.pResource != nullptr ? unit.pResource->pParam : nullptr;
}
ActorFadeOwner& GetActor(const ActorModelUnitA& unit) { return *unit.GetActor(); }

/// The actor's transform: its rotation's rows and its position
nn::util::MatrixRowMajor4x3f GetActorMatrix(const ActorFadeOwner& actor) {
    nn::util::MatrixRowMajor4x3f m;
    const nn::util::Float3* pRows = actor.rotation;
    m.m[0][0] = pRows[0].x; m.m[0][1] = pRows[0].y; m.m[0][2] = pRows[0].z; m.m[0][3] = actor.position.x;
    m.m[1][0] = pRows[1].x; m.m[1][1] = pRows[1].y; m.m[1][2] = pRows[1].z; m.m[1][3] = actor.position.y;
    m.m[2][0] = pRows[2].x; m.m[2][1] = pRows[2].y; m.m[2][2] = pRows[2].z; m.m[2][3] = actor.position.z;
    return m;
}

// ---- the stack and the lists -------------------------------------------------------------------------------------

/// A unit off the job's stack, or null (the units' first unit's mark ends it)
ActorModelUnitA* PopUnit(ActorModelUnitJob& job, const ActorUnitStackNode* pEnd) {
    nn::os::AtomicRef<ActorUnitStackNode*> head(job.pStack);
    ActorUnitStackNode* pNode = head.load(nn::os::MemoryOrder_Relaxed);
    for (;;) {
        if (pNode == nullptr) return nullptr;
        ActorUnitStackNode* pNext = pNode->pNext == pEnd ? nullptr : pNode->pNext;
        if (head.compare_exchange_weak(pNode, pNext, nn::os::MemoryOrder_Relaxed, nn::os::MemoryOrder_Relaxed)) break;
    }
    return ActorModelUnitA::FromStackNode(pNode);
}

void InitList(ActorUnitList& list) {
    list.head.pNext = &list.head;
    list.head.pPrev = &list.head;
    list.count = 0;
    list.nodeOffset = NN_OFFSETOF(ActorModelUnitA, listNode);
}
void PushFront(ActorUnitList& list, ActorModelUnitA& unit) {
    ActorUnitListNode* pNode = reinterpret_cast<ActorUnitListNode*>(reinterpret_cast<u8*>(&unit) + list.nodeOffset);
    ActorUnitListNode* pFirst = list.head.pNext;
    list.head.pNext = pNode;
    pNode->pNext = pFirst;
    pNode->pPrev = &list.head;
    if (pFirst != nullptr) pFirst->pPrev = pNode;
    ++list.count;
}

// ---- the ranks ---------------------------------------------------------------------------------------------------

/// The unit's key in the rank, and whether it may be ranked (a distance of none is not, unless the key is inverted:
/// minus the inverse distance, the nearest last)
template <typename Inverts>
bool GetRankKey(const ActorModelUnitA& unit, Inverts inverts, f32* pKey) {
    const f32 distance = unit.distance2;
    if (inverts(unit)) {
        *pKey = (!IsUnset(distance) && distance != 0.0f) ? -1.0f / distance : -kMaxFloat;
        return true;
    }
    *pKey = distance;
    return !IsUnset(distance);
}
/// The same for a unit already ranked (none: 0)
template <typename Inverts>
f32 GetRankedKey(const ActorModelUnitA& unit, Inverts inverts) {
    f32 key;
    if (!GetRankKey(unit, inverts, &key)) return 0.0f;
    return key;
}

/// The unit put among the rank's nearest (moved up when it is there already)
template <typename Inverts>
void InsertRanked(ActorUnitRank& rank, ActorModelUnitA& unit, Inverts inverts) {
    f32 key;
    if (!GetRankKey(unit, inverts, &key)) return;
    s32 count = rank.count;
    if (count == rank.capacity) {
        const s32 last = count - 1;
        const ActorModelUnitA* pLast = rank.pUnits[static_cast<u32>(last) < ActorUnitRank::Capacity ? last : 0];
        if (GetRankedKey(*pLast, inverts) <= key) return;
        count = rank.count;
    }
    s32 at = count;
    for (s32 i = 0; i < count; ++i) {
        ActorModelUnitA* pRanked = rank.pUnits[i];
        if (pRanked == &unit) {
            if (at != rank.count) {
                __builtin_memmove(&rank.pUnits[at + 1], &rank.pUnits[at], static_cast<u64>(i - at) * sizeof(rank.pUnits[0]));
                rank.pUnits[at < ActorUnitRank::Capacity ? at : 0] = &unit;
            }
            return;
        }
        if (GetRankedKey(*pRanked, inverts) > key && i < at) at = i;
    }
    if (count < rank.capacity) {
        if (count != at) {
            __builtin_memmove(&rank.pUnits[at + 1], &rank.pUnits[at], static_cast<u64>(count - at) * sizeof(rank.pUnits[0]));
        }
        rank.pUnits[at < ActorUnitRank::Capacity ? at : 0] = &unit;
        ++rank.count;
    } else {
        __builtin_memmove(&rank.pUnits[at + 1], &rank.pUnits[at],
                          static_cast<u64>(rank.capacity - 1 - at) * sizeof(rank.pUnits[0]));
        rank.pUnits[at < ActorUnitRank::Capacity ? at : 0] = &unit;
    }
}

// ---- the root ----------------------------------------------------------------------------------------------------

/// Whether the unit's parameter cuts the links at it
bool IsLinkDetached(const ActorModelUnitA* pUnit) {
    if (pUnit == nullptr) return false;
    const ActorModelUnitParam* pParam = GetParam(*pUnit);
    return pParam != nullptr && (*GetParamLinkDetached(pParam) & 1) != 0;
}

struct LinkStep {
    const ProcLink* pLink;      // null: none
    ActorModelUnitA* pNext;     // the linked proc's unit
    bool isActive;              // the linked proc's state is 4 or 5
};

/// The link a unit follows up (the game's code, inlined twice): its own while alive, else its parent unit's
LinkStep FollowLink(ActorModelUnitA& unit) {
    const ProcLink* pLink = nullptr;
    if (unit.link.IsSet() && unit.link.IsAlive()) {
        pLink = &unit.link;
    } else if (ActorModelUnitA* pParent = unit.pParent; pParent != nullptr && pParent->link.IsSet() && pParent->link.IsAlive()) {
        pLink = &pParent->link;
    }
    if (pLink == nullptr) return {nullptr, nullptr, false};
    // (tested again without the lock: a proc gone in between is taken by its handle)
    const ProcLinkHolder* pHolder = pLink->pHolder;
    if (pHolder->id != pLink->id || pHolder->pProc == nullptr || !IsProcAlive(pHolder->pProc)) {
        ProcHandle handle = TakeProcHandle(*pLink);
        const ProcLink* pResult = pLink;
        if (handle.pProc != nullptr) {
            const ActorFadeModelHolder* pModels = handle.pProc->pModelHolder;
            if (IsLinkDetached(pModels != nullptr ? pModels->pUnitA : nullptr)) pResult = nullptr;
        }
        ReleaseProcHandle(&handle);
        return {pResult, nullptr, false};
    }
    const ActorFadeOwner* pProc = static_cast<const ActorFadeOwner*>(pHolder->pProc);
    ActorModelUnitA* pNext = nullptr;
    if (pProc->pModelHolder != nullptr) {
        pNext = pProc->pModelHolder->pUnitA;
        if (IsLinkDetached(pNext)) return {nullptr, nullptr, false};
    }
    return {pLink, pNext, (nn::util::ToUnderlying(pProc->state) & ~1) == nn::util::ToUnderlying(ActorState::Active)};
}

/// The units a link has led to (a ring of 32, the game's)
struct VisitedUnits {
    static constexpr s32 Capacity = 32;
    const ActorModelUnitA* pUnits[Capacity];
    s32 start = 0;
    s32 count = 0;

    bool Contains(const ActorModelUnitA* pUnit) const {
        for (s32 i = 0; i < count; ++i) {
            if (pUnits[(start + i) % Capacity] == pUnit) return true;
        }
        return false;
    }
    void Push(const ActorModelUnitA* pUnit) {
        if (count >= Capacity) {
            --count;
            start = (start + 1) % Capacity;
        }
        pUnits[(start + count) % Capacity] = pUnit;
        ++count;
    }
};

/// The unit's root (+0x88): the last unit of its links' chain (none for a cycle, a proc not active or a chain of the
/// unit alone). Whether it has one tells which of the job's lists it goes in
bool UpdateRoot(ActorModelUnitA& unit, ActorModelUnitA** ppRoot) {
    LinkStep step = FollowLink(unit);
    if (step.pLink == nullptr || !step.pLink->IsSet()) {
        unit.pRoot = nullptr;
        *ppRoot = nullptr;
        return false;
    }
    VisitedUnits visited;
    visited.Push(&unit);
    ActorModelUnitA* pLast = &unit;
    for (;;) {
        ActorModelUnitA* pCurrent = step.pNext;
        if (!step.pLink->IsAlive()) break;
        if (!step.isActive || pCurrent == nullptr || visited.Contains(pCurrent)) {
            unit.pRoot = nullptr;
            *ppRoot = nullptr;
            return true;
        }
        visited.Push(pCurrent);
        step = FollowLink(*pCurrent);
        pLast = pCurrent;
        if (step.pLink == nullptr || !step.pLink->IsSet()) break;
    }
    if (pLast == &unit) {
        unit.pRoot = nullptr;
        *ppRoot = nullptr;
        return false;
    }
    unit.pRoot = pLast;
    *ppRoot = pLast;
    return true;
}

// ---- the shown state ---------------------------------------------------------------------------------------------

/// Whether the switch target or the link's parts keep the actor shown (the game's test of the unit's shown links)
bool IsShownByLinks(const ActorShownLinks& links) {
    if ((links.pActor->flags4a8 & ActorFlag_LinksOff) != 0) return false;
    const ActorFadeModelHolder* pModels = links.pActor->pModelHolder;
    ActorModelSwitchTarget* pTarget = pModels != nullptr ? pModels->pSwitchTarget : nullptr;
    if (pTarget->IsSwitchedOff()) return false;
    const ActorShownLinkPart* pA = links.pParts[0];
    const ActorShownLinkPart* pB = links.pParts[1];
    return (pA != nullptr && pA->count > 0) || (pB != nullptr && pB->count > 0) || (pA != nullptr && (pA->flags & 4) != 0) ||
           (pB != nullptr && (pB->flags & 4) != 0);
}

/// Whether the model's slots have work pending (a slot taken and its flag's bit 0 or 1 set)
bool HasPendingSlots(const ActorModelSlots& slots) {
    for (const ActorModelSlot& slot : slots.slots) {
        if (slot.pTarget != nullptr && (slot.flags & 3) != 0) return true;
    }
    return false;
}

/// The hidden bits (37..39) from the shown bit
u64 MakeHidden(u64 flags, const ActorModelUnitA& unit, bool isForced) {
    if ((flags & UnitFlag::Shown) == 0 || isForced || (flags & UnitFlag::ForceHidden) != 0 ||
        ((flags & UnitFlag::HiddenFar) != 0 && unit.lodClass > 3)) {
        flags |= UnitFlag::HiddenA | UnitFlag::HiddenB;
    } else {
        flags = (flags & ~UnitFlag::HiddenMask) | UnitFlag::HiddenA;
    }
    return flags & ~(UnitFlag::ShownMade | (1ull << 9));
}

/// The motion of a body over the step: its centre's and its rotation's change (times the physics' step), the game's
bool HasBodyTurned(const ActorBody& body, nn::util::Float3* pMove, nn::util::Float3* pTurn) {
    const f32 step = static_cast<const PreActorPhysicsSystem*>(engine::pPhysicsSystem)->pWorld->timeStep;
    const auto isBad = [](const nn::util::MatrixRowMajor4x3f& m) {
        for (const auto& row : m.m) {
            for (f32 v : row) {
                if (__builtin_isnan(v)) return true;
            }
        }
        return false;
    };
    // (a matrix with a NaN: the game logs the body's name and takes no motion)
    if (isBad(body.transform) || isBad(body.previous)) {
        *pMove = {0.0f, 0.0f, 0.0f};
        *pTurn = {0.0f, 0.0f, 0.0f};
        return false;
    }
    nn::util::Float3 c;
    nn::os::LockMutex(const_cast<nn::os::MutexType*>(&body.mutex));
    body.pShape->GetCenter(&c, &body);
    nn::os::UnlockMutex(const_cast<nn::os::MutexType*>(&body.mutex));
    const auto& a = body.transform.m;
    const auto& b = body.previous.m;
    pMove->x = step * ((a[0][3] + c.y * a[0][1] + c.x * a[0][0] + c.z * a[0][2]) - (b[0][3] + c.y * b[0][1] + c.x * b[0][0] + c.z * b[0][2]));
    pMove->y = step * ((a[1][3] + c.y * a[1][1] + c.x * a[1][0] + c.z * a[1][2]) - (b[1][3] + c.y * b[1][1] + c.x * b[1][0] + c.z * b[1][2]));
    pMove->z = step * ((a[2][3] + c.y * a[2][1] + c.x * a[2][0] + c.z * a[2][2]) - (b[2][3] + c.y * b[2][1] + c.x * b[2][0] + c.z * b[2][2]));

    // the rotations as quaternions (w, x, y, z), the largest component first
    const auto toQuat = [](const f32 (&m)[3][4], f64* pW, f64* pX, f64* pY, f64* pZ) {
        const f64 m00 = m[0][0], m01 = m[0][1], m02 = m[0][2];
        const f64 m10 = m[1][0], m11 = m[1][1], m12 = m[1][2];
        const f64 m20 = m[2][0], m21 = m[2][1], m22 = m[2][2];
        const f64 w2 = (m00 + m11 + m22 + 1.0) * 0.25;
        const f64 x2 = w2 + (m11 + m22) * -0.5;
        const f64 y2 = w2 + (m00 + m22) * -0.5;
        const f64 z2 = w2 + (m00 + m11) * -0.5;
        enum { W, X, Y, Z } largest;
        if (w2 <= x2) {
            largest = x2 <= y2 ? (z2 < y2 ? Y : Z) : (x2 <= z2 ? Z : X);
        } else if (w2 <= y2) {
            largest = z2 < y2 ? Y : Z;
        } else {
            largest = z2 < w2 ? W : Z;
        }
        f64 s;
        switch (largest) {
        case X:
            *pX = std::sqrt(x2); s = 0.25 / *pX;
            *pW = (m21 - m12) * s; *pY = (m01 + m10) * s; *pZ = (m02 + m20) * s;
            break;
        case Y:
            *pY = std::sqrt(y2); s = 0.25 / *pY;
            *pW = (m02 - m20) * s; *pZ = (m12 + m21) * s; *pX = (m01 + m10) * s;
            break;
        case W:
            *pW = std::sqrt(w2); s = 0.25 / *pW;
            *pX = (m21 - m12) * s; *pY = (m02 - m20) * s; *pZ = (m10 - m01) * s;
            break;
        case Z:
            *pZ = std::sqrt(z2); s = 0.25 / *pZ;
            *pW = (m10 - m01) * s; *pX = (m02 + m20) * s; *pY = (m12 + m21) * s;
            break;
        }
    };
    f64 w1, x1, y1, z1, w2, x2, y2, z2;
    toQuat(a, &w1, &x1, &y1, &z1);
    toQuat(b, &w2, &x2, &y2, &z2);
    const f64 norm2 = x2 * x2 + w2 * w2 + y2 * y2 + z2 * z2;
    if (2.220446049250313e-16 < norm2) {
        const f64 inv = 1.0 / norm2;
        w2 *= inv; x2 *= inv; y2 *= inv; z2 *= inv;
    }
    // the turn from the previous rotation: the current one times the previous one's inverse
    x2 = -x2; y2 = -y2; z2 = -z2;
    f64 rw = ((-(x2 * x1) + w2 * w1) - y2 * y1) - z2 * z1;
    f64 rx = (x1 * w2 + x2 * w1 + z2 * y1) - y2 * z1;
    f64 ry = -(z2 * x1) + y2 * w1 + w2 * y1 + x2 * z1;
    f64 rz = ((x1 * y2 + z2 * w1) - x2 * y1) + w2 * z1;
    constexpr f64 kTiny = 6.717876107565926e-140;
    constexpr f64 kShrink = 4.306075028866389e-155;
    f64 n = std::sqrt(rx * rx + rw * rw + ry * ry + rz * rz);
    if (kTiny < n) {
        if (n == __builtin_inf()) {
            rx *= 3.7291703656001034e-155; rw *= 3.7291703656001034e-155;
            ry *= 3.7291703656001034e-155; rz *= 3.7291703656001034e-155;
            n = std::sqrt(rx * rx + rw * rw + ry * ry + rz * rz);
        }
        const f64 inv = 1.0 / n;
        rw *= inv; rx *= inv; ry *= inv; rz *= inv;
    }
    f64 ax = 0.0, ay = 0.0, az = 0.0, angle = 0.0;
    if (0.0 <= rw) {
        f64 m = std::sqrt(ry * ry + rx * rx + rz * rz);
        if (kTiny < m) {
            if (m == __builtin_inf()) {
                ry *= kShrink; rx *= kShrink; rz *= kShrink;
                m = std::sqrt(ry * ry + rx * rx + rz * rz);
            }
            const f64 inv = 1.0 / m;
            ax = rx * inv; ay = ry * inv; az = rz * inv;
        }
        if (rw <= 1.0) angle = std::acos(rw) * 2.0;
    } else {
        f64 m = std::sqrt(ry * ry + rx * rx + rz * rz);
        if (m <= kTiny) {
        } else if (m == __builtin_inf()) {
            ry *= -kShrink; rx *= -kShrink; rz *= -kShrink;
            const f64 inv = 1.0 / std::sqrt(ry * ry + rx * rx + rz * rz);
            ax = rx * inv; ay = ry * inv; az = rz * inv;
        } else {
            const f64 inv = 1.0 / m;
            ax = inv * -rx; ay = inv * -ry; az = inv * -rz;
        }
        if (-1.0 <= rw) angle = std::acos(-rw) * 2.0;
    }
    angle *= static_cast<f64>(step);
    pTurn->x = static_cast<f32>(ax * angle);
    pTurn->y = static_cast<f32>(angle * ay);
    pTurn->z = static_cast<f32>(angle * az);
    return true;
}

bool IsStill(const nn::util::Float3& linear, const nn::util::Float3& angular) {
    return __builtin_fabsf(linear.x) <= kLinearStill && __builtin_fabsf(linear.y) <= kLinearStill &&
           __builtin_fabsf(linear.z) <= kLinearStill && __builtin_fabsf(angular.x) <= kAngularStill &&
           __builtin_fabsf(angular.y) <= kAngularStill && __builtin_fabsf(angular.z) <= kAngularStill;
}

/// Whether the body is still by its velocities
bool IsBodyStill(const ActorBody& body) {
    nn::util::Float3 linear, angular;
    GetBodyLinearVelocity(&body, &linear, true);
    GetBodyAngularVelocity(&body, &angular, true);
    return IsStill(linear, angular);
}

/// Whether the main body's transform is the actor's (each element within 0.01)
bool IsAtActor(const ActorBody& body, const ActorFadeOwner& actor) {
    const nn::util::MatrixRowMajor4x3f m = GetActorMatrix(actor);
    for (s32 r = 0; r < 3; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            if (!(__builtin_fabsf(body.transform.m[r][c] - m.m[r][c]) <= kMatrixStill)) return false;
        }
    }
    return true;
}

/// Whether a body of a group moved (the game's per-body test when the bodies' lit bit does not tell)
bool HasBodyMoved(const ActorModelUnitA& unit, const ActorUnitPhysics& physics, const ActorBody& body, bool isTested,
                  u32 groupIndex, s32 bodyIndex) {
    const ActorFadeOwner& actor = GetActor(unit);
    const bool isMain = &body == physics.pMainBody;
    if ((static_cast<u64>(unit.flags) & UnitFlag::NoMotionTest) == 0) {
        nn::util::Float3 move, turn;
        HasBodyTurned(body, &move, &turn);
        if (kLinearStill < __builtin_fabsf(move.x) || kLinearStill < __builtin_fabsf(move.y) ||
            kLinearStill < __builtin_fabsf(move.z) || kAngularStill < __builtin_fabsf(turn.x) ||
            kAngularStill < __builtin_fabsf(turn.y) || kAngularStill < __builtin_fabsf(turn.z)) {
            return true;
        }
        return isMain && !IsAtActor(body, actor);
    }
    if (!isMain) isTested = true;
    if (isTested) {
        if (!IsBodyStill(body)) return true;
        if (!isMain) return false;
        const nn::util::MatrixRowMajor4x3f m = GetActorMatrix(actor);
        return !IsMatrixNearlyEqual(kMatrixStill, &body.transform, &m);
    }
    // the main body, tested by its anchor: one that is free (or none) asks for the transform's test
    bool isFree = true;
    if (static_cast<s32>(groupIndex) < physics.groupCount) {
        const ActorBodyGroup* pGroup = physics.ppGroups[groupIndex]->pGroup;
        if (bodyIndex < pGroup->anchorCount && pGroup->pAnchors != nullptr) {
            const ActorBodyAnchor* pAnchor = pGroup->pAnchors[bodyIndex].pAnchor;
            if (pAnchor != nullptr) isFree = (pAnchor->key & 0xffff) == 0xffff || 0xfffeffffu < pAnchor->key;
        }
    }
    if (!IsBodyStill(body)) return true;
    if (!isFree) return false;
    const nn::util::MatrixRowMajor4x3f m = GetActorMatrix(actor);
    return !IsMatrixNearlyEqual(kMatrixStill, &body.transform, &m);
}

const ActorBodyGroup* GetGroup(const ActorUnitPhysics& physics, u32 index) {
    if (static_cast<s32>(index) < physics.groupCount) return physics.ppGroups[index]->pGroup;
    return physics.pMoreGroups->GetGroup(static_cast<s32>(index) - physics.groupCount);
}

/// The motion state (bits 28..30) and whether the bodies tell a motion
u64 UpdateMotion(ActorModelUnitA& unit, u64 shownFlags, const ActorBody* pSingle) {
    const ActorUnitPhysics* pPhysics = unit.pPhysics;
    if (pPhysics == nullptr) return static_cast<u64>(unit.flags) & ~UnitFlag::MotionMask;
    const ActorModelUnitParam* pParam = GetParam(unit);
    u64 moved = 0;
    u64 lit = 0;
    bool hasActive = false;
    if (pSingle != nullptr) {
        const ActorBodyFlag bodyFlags = pSingle->flags;
        if ((shownFlags & UnitFlag::LitBodies) == 0) {
            moved = 1;
            if (IsBodyStill(*pSingle)) {
                const nn::util::MatrixRowMajor4x3f m = GetActorMatrix(GetActor(unit));
                moved = IsMatrixNearlyEqual(kMatrixStill, &pSingle->transform, &m) ? 0 : 1;
            }
        } else {
            moved = nn::util::HasAny(bodyFlags, ActorBodyFlag::Lit);
        }
        lit = nn::util::HasAny(bodyFlags, ActorBodyFlag::Lit);
        if (lit != 0 && moved != 0) {
            return (static_cast<u64>(unit.flags) & ~UnitFlag::MotionMask) | UnitFlag::MotionStill | UnitFlag::MotionLit | UnitFlag::MotionTested;
        }
        hasActive = true;   // (b11: the single body counts as one)
    }
    u32 count = static_cast<u32>(pPhysics->groupCount);
    if (pPhysics->pMoreGroups != nullptr) count += static_cast<u32>(pPhysics->pMoreGroups->GetGroupCount());
    bool anyActive = false;
    u64 prev = moved;
    for (u32 g = 0; g < count; ++g) {
        const ActorBodyGroup* pGroup = GetGroup(*pPhysics, g);
        bool isTested = false;
        for (s32 i = 0; i < pGroup->bodyCount; ++i) {
            const ActorBody& body = *pGroup->pBodies[i].pBody;
            u64 result;
            if (!nn::util::HasAny(body.flags, ActorBodyFlag::Inactive)) {
                lit = lit == 0 ? nn::util::HasAny(body.flags, ActorBodyFlag::Lit) : 1;
                anyActive = true;
                isTested = true;
                result = 1;
                if ((prev & 1) == 0) {
                    result = (shownFlags & UnitFlag::LitBodies) != 0
                                 ? nn::util::HasAny(body.flags, ActorBodyFlag::Lit)
                                 : (HasBodyMoved(unit, *pPhysics, body, isTested, g, i) ? 1 : 0);
                }
            } else if (pParam == nullptr) {
                result = 1;
                if ((prev & 1) == 0) {
                    isTested = false;
                    result = (shownFlags & UnitFlag::LitBodies) != 0
                                 ? nn::util::HasAny(body.flags, ActorBodyFlag::Lit)
                                 : (HasBodyMoved(unit, *pPhysics, body, isTested, g, i) ? 1 : 0);
                }
            } else if (((prev | ~static_cast<u64>(*GetParamStillBodies(pParam))) & 1) != 0) {
                result = prev;
            } else {
                isTested = false;
                result = (shownFlags & UnitFlag::LitBodies) != 0
                             ? nn::util::HasAny(body.flags, ActorBodyFlag::Lit)
                             : (HasBodyMoved(unit, *pPhysics, body, isTested, g, i) ? 1 : 0);
            }
            if ((result & 1) != 0 && lit != 0) {
                const u64 state = (hasActive || anyActive) ? (UnitFlag::MotionStill | UnitFlag::MotionLit)
                                                           : UnitFlag::MotionLit;
                return (static_cast<u64>(unit.flags) & ~UnitFlag::MotionMask) | state | UnitFlag::MotionTested;
            }
            prev = result;
        }
    }
    const bool isNone = !(hasActive || anyActive);
    u64 state = (static_cast<u64>(unit.flags) & ~UnitFlag::MotionMask) | (isNone ? 0 : UnitFlag::MotionStill);
    if (lit != 0) state |= UnitFlag::MotionLit;
    if ((prev & 1) != 0) state |= UnitFlag::MotionTested;
    return state;
}

/// The unit's shown state of the frame: the update kind counted down, the hidden bits, the links that keep it shown,
/// the copies of its motion bits, and its bodies' motion (bits 28..31)
void UpdateShownState(ActorModelUnitA& unit) {
    ActorFadeOwner& actor = GetActor(unit);
    const ActorModelUnitParam* pParam = GetParam(unit);
    nn::os::AtomicRef<u32> update(unit.updateFlags);
    u32 old = update.load(nn::os::MemoryOrder_Relaxed);
    bool isStepped;
    bool hasUpdate;
    for (;;) {
        isStepped = (old & 6) != 0;
        if (!isStepped) {
            hasUpdate = old != 0;
            break;
        }
        if (update.compare_exchange_weak(old, old - 2, nn::os::MemoryOrder_Relaxed, nn::os::MemoryOrder_Relaxed)) {
            hasUpdate = true;
            break;
        }
    }

    u64 flags;
    const ActorModelLink* pModel = unit.pModelLink;
    const ActorModelSlots* pSlots = pModel != nullptr ? pModel->pSlots : nullptr;
    const bool hasSlots = pSlots != nullptr && (pSlots->slots[0].pTarget != nullptr || pSlots->slots[1].pTarget != nullptr ||
                                                pSlots->slots[2].pTarget != nullptr || pSlots->slots[3].pTarget != nullptr);
    if (!hasSlots) {
        flags = static_cast<u64>(unit.flags) & ~UnitFlag::HasModel;
        unit.flags = static_cast<ActorUnitFlag>(flags);
    } else {
        bool isKept = (static_cast<u64>(unit.flags) & UnitFlag::SlotsPending) != 0;
        bool checksSlots = isKept;
        if (!isKept) {
            const ActorModelLink* pCast = pModel->Cast(
                static_cast<const ActorTypeObject*>(engine::MakeTypeObject(pActorModelLinkType, pActorModelLinkTypeVtable)));
            if (pCast != nullptr && ((pCast->castFlags ^ 0xffff) & 3) == 0) {
                isKept = true;
                checksSlots = unit.pModelLink->pSlots != nullptr;
            }
        }
        if (isKept) {
            if (checksSlots && HasPendingSlots(*unit.pModelLink->pSlots)) {
                u32 expected = update.load(nn::os::MemoryOrder_Relaxed);
                while (!update.compare_exchange_weak(expected, (expected & ~6u) | 4u, nn::os::MemoryOrder_Relaxed,
                                                     nn::os::MemoryOrder_Relaxed)) {
                }
                isStepped = false;
            }
            flags = MakeHidden(static_cast<u64>(unit.flags) & ~UnitFlag::HasModel, unit, true);
            goto made;
        }
        flags = static_cast<u64>(unit.flags) | UnitFlag::HasModel;
        unit.flags = static_cast<ActorUnitFlag>(flags);
    }
    if (hasUpdate) {
        flags = MakeHidden(flags, unit, (old & 1) != 0);
        goto made;
    }
    if (((actor.flags518 ^ 0xff) & 0xf) != 0) {
        flags = MakeHidden(flags, unit, false);
        goto made;
    }
    if (unit.parentIndex != 0xffff) {
        PreActorParentList* pParents = static_cast<const PreActorPhysicsSystem*>(engine::pPhysicsSystem)->pWorld->pParents;
        const u32 index = unit.parentIndex;
        if (index < pParents->count) {
            nn::os::LockMutex(&pParents->mutex);
            const PreActorParent* pParent = pParents->pEntries[pParents->count <= index ? 0 : index].pParent;
            const bool isAttached = pParent != nullptr && (pParent->pAttachedA != nullptr || pParent->pAttachedB != nullptr);
            nn::os::UnlockMutex(&pParents->mutex);
            flags = static_cast<u64>(unit.flags);
            if (isAttached) {
                flags = MakeHidden(flags, unit, false);
                goto made;
            }
        }
    }
    if ((flags & UnitFlag::RequestPending) != 0) {
        RequestActorC(actor, 0);
        flags = static_cast<u64>(unit.flags) & ~UnitFlag::RequestPending;
    }
    if ((flags & UnitFlag::Shown) == 0 || (flags & UnitFlag::ForceHidden) != 0 ||
        ((flags & UnitFlag::HiddenFar) != 0 && unit.lodClass > 3)) {
        flags = (flags & ~UnitFlag::HiddenA) | UnitFlag::HiddenB;
    } else {
        flags &= ~UnitFlag::HiddenMask;
    }
    unit.flags = static_cast<ActorUnitFlag>(flags);
    {
        bool isAlwaysShown = (flags & UnitFlag::LodOneA) != 0;
        if (!isAlwaysShown) {
            if ((pParam == nullptr || (*GetParamAlwaysShown(pParam) & 1) == 0) && unit.pShownLinks != nullptr &&
                IsShownByLinks(*unit.pShownLinks)) {
                isAlwaysShown = true;
            } else if (const ActorModelUnitA* pParent = unit.pParent; pParent != nullptr && pParent->link.IsSet()) {
                isAlwaysShown = pParent->link.IsAlive();
            }
        }
        unit.flags = static_cast<ActorUnitFlag>((static_cast<u64>(unit.flags) & ~((1ull << 9) | UnitFlag::AlwaysShown | UnitFlag::LodOneB)) |
                     (isAlwaysShown ? UnitFlag::AlwaysShown : 0));
        const bool isLinkShown = (pParam == nullptr || *GetParamAlwaysShown(pParam) != 1) && unit.pShownLinks != nullptr &&
                                 IsShownByLinks(*unit.pShownLinks);
        flags = (static_cast<u64>(unit.flags) & ~UnitFlag::ShownByLink) | (isLinkShown ? UnitFlag::ShownByLink : 0);
    }

made:
    if ((flags & UnitFlag::Stepped) != 0 && !isStepped) flags &= ~UnitFlag::Stepped;
    const u64 moves = (flags >> 15) & 1;
    const u64 movesWithModel = (flags >> 16) & 1;
    const u64 shown = (flags & ~(0xfull << 24)) | (moves << 25) | (moves << 24) | (movesWithModel << 27) | (movesWithModel << 26);
    unit.flags = static_cast<ActorUnitFlag>(shown);

    // moved: by the single body's velocities and transform (the kinematic one by its rigid object)
    const ActorRigidController* pController = unit.pPhysics != nullptr ? unit.pPhysics->pController : nullptr;
    const ActorBody* pSingle = pController != nullptr ? pController->pObject->pBody : nullptr;
    u64 state;
    if ((flags & UnitFlag::Moves) == 0 || (flags & UnitFlag::NoMoveTest) != 0 || pSingle == nullptr) {
        state = shown & ~UnitFlag::Moved;
    } else if (pSingle->motionKind == 0) {
        ActorRigidObject* pObject = pController->pObject;
        bool isMoved = true;
        if (pObject->GetSpeed() <= 0.0f) {
            const nn::util::Float3& drift = pObject->pMotion->drift;
            if (__builtin_fabsf(drift.x) <= kAngularStill && __builtin_fabsf(drift.y) <= kAngularStill &&
                __builtin_fabsf(drift.z) <= kAngularStill) {
                const ActorRigidShapes& shapes = *pObject->pShapes;
                const ActorRigidShapeState* pState = shapes.pStates[shapes.current < 3 ? shapes.current : 0];
                if (pState->kind != 1 || nn::util::HasAny(pObject->pBody->flags, ActorBodyFlag::Inactive)) isMoved = false;
            }
        }
        state = isMoved ? (static_cast<u64>(unit.flags) | UnitFlag::Moved) : (static_cast<u64>(unit.flags) & ~UnitFlag::Moved);
    } else if ((shown & UnitFlag::LitBodies) != 0) {
        state = (shown & ~UnitFlag::Moved) | (static_cast<u64>(nn::util::HasAny(pSingle->flags, ActorBodyFlag::Lit)) << 31);
    } else {
        bool isMoved = true;
        if (IsBodyStill(*pSingle)) {
            const nn::util::MatrixRowMajor4x3f m = GetActorMatrix(actor);
            isMoved = !IsMatrixNearlyEqual(kMatrixStill, &pSingle->transform, &m);
        }
        state = isMoved ? (static_cast<u64>(unit.flags) | UnitFlag::Moved) : (static_cast<u64>(unit.flags) & ~UnitFlag::Moved);
    }
    unit.flags = static_cast<ActorUnitFlag>(state);
    if ((flags & (UnitFlag::Moves | UnitFlag::MovesWithModel)) == 0) {
        state = UpdateMotion(unit, shown, pSingle);
    } else {
        state &= ~UnitFlag::MotionMask;
    }
    unit.flags = static_cast<ActorUnitFlag>(state);
}

// ---- the bounds and the views ------------------------------------------------------------------------------------

struct UnitBounds {
    nn::util::Float3 center;       // rotated with the actor (or not: see GetParamRotatedCenter)
    f32 radius;
    nn::util::Float3 boxCenter;    // the box's centre, not rotated
    f32 width;                     // the box's horizontal radius and its margin
    f32 height;
};

UnitBounds CalcBounds(const ActorModelUnitA& unit) {
    const ActorFadeOwner& actor = GetActor(unit);
    const ActorModelUnitParam* pParam = GetParam(unit);
    UnitBounds b;
    const nn::util::Float3& lo = actor.boundsMin;
    const nn::util::Float3& hi = actor.boundsMax;
    const nn::util::Float3& p = actor.position;
    if (hi.x < lo.x || hi.y < lo.y || hi.z < lo.z) {
        b.center = p;
        b.radius = 0.0f;
        b.boxCenter = p;
        b.width = 0.0f;
        b.height = 0.0f;
        return b;
    }
    const f32 scale = pParam != nullptr ? *GetParamBoundsScale(pParam) : 1.0f;
    const nn::util::Float3& s = actor.scale;
    const f32 cx = s.x * 0.5f * (lo.x + hi.x);
    const f32 cy = (lo.y + hi.y) * s.y * 0.5f;
    const f32 cz = s.z * 0.5f * (lo.z + hi.z);
    const bool isRotated = unit.pQuery == nullptr || (pParam != nullptr && (*GetParamRotatedCenter(pParam) & 1) != 0);
    if (isRotated) {
        const nn::util::Float3* r = actor.rotation;
        b.center.x = p.x + cx * r[0].x + cy * r[0].y + cz * r[0].z;
        b.center.y = p.y + cx * r[1].x + cy * r[1].y + cz * r[1].z;
        b.center.z = p.z + cx * r[2].x + cy * r[2].y + cz * r[2].z;
    } else {
        b.center = {cx + p.x, cy + p.y, cz + p.z};
    }
    b.boxCenter = {cx + p.x, cy + p.y, cz + p.z};
    const f32 halfX = (hi.x - lo.x) * s.x * 0.5f;
    const f32 halfZ = (hi.z - lo.z) * s.z * 0.5f;
    const f32 flat2 = halfX * halfX + halfZ * halfZ;
    f32 height = s.y * (hi.y - lo.y);
    b.radius = __builtin_sqrtf(flat2 + height * 0.5f * height * 0.5f) * scale;
    f32 margin;
    if ((static_cast<u64>(unit.flags) & UnitFlag::SlimMargin) == 0) {
        height += 1.4f;
        margin = 1.4f;
    } else {
        margin = 0.555f;
    }
    b.width = margin + scale * __builtin_sqrtf(flat2);
    b.height = height;
    return b;
}

struct ViewScan {
    f32 nearest2 = Unset();     // the nearest view's distance squared (none: unset)
    bool isAllNear = true;      // each near test passed
    u8 lodClass = 0;
    u8 visibility = 0;          // 1: out of the views, 3: in one
    bool isOpen = true;         // the unit's cover was measured in the last view (no occluder was near)
    f32 cover = 0.0f;           // the cover tests' largest margins and scale
    f32 coverFar = 0.0f;
    f32 coverScale = 0.0f;
};

nn::util::Float3 ToView(const ActorUnitView& view, const nn::util::Float3& p) {
    const auto& c = view.viewColumns;
    return {c[3][0] + p.y * c[1][0] + p.x * c[0][0] + p.z * c[2][0], c[3][1] + p.y * c[1][1] + p.x * c[0][1] + p.z * c[2][1],
            c[3][2] + p.y * c[1][2] + p.x * c[0][2] + p.z * c[2][2]};
}
/// The largest of the near planes' distances of a point in the view's space
f32 MaxNearPlane(const ActorUnitView& view, const nn::util::Float3& v) {
    f32 best = -kMaxFloat;
    for (const auto& plane : view.nearPlanes) {
        const f32 d = -plane[3] + plane[1] * v.y + plane[0] * v.x + plane[2] * v.z;
        best = d > best ? d : best;
    }
    return best;
}
/// The side planes' margins of a sphere in the camera's space: false when it is out of one; the smaller of planes 0
/// and 1, and of planes 2 and 3
bool GetSideMargins(const ActorUnitView& view, f32 margin, f32 x, f32 y, f32 z, f32* pA, f32* pB) {
    f32 m[4];
    for (s32 i = 0; i < 4; ++i) {
        const auto& p = view.sidePlanes[i];
        m[i] = (p[3] + margin) - (p[0] * x + y * p[1] + z * p[2]);
        if (m[i] <= 0.0f) return false;
    }
    *pA = m[1] <= m[0] ? m[1] : m[0];
    *pB = m[3] <= m[2] ? m[3] : m[2];
    return true;
}
f32 Max(f32 a, f32 b) { return a <= b ? b : a; }

/// A sphere's cover in a view's camera: false when it is out of it
bool MeasureSphere(const ActorUnitView& view, f32 margin, f32 x, f32 y, f32 z, f32* pA, f32* pB, f32* pScale) {
    if (!GetSideMargins(view, margin, x, y, z, pA, pB)) return false;
    *pScale = 1.0f / __builtin_fabsf(view.projectionScale * z);
    if (margin + margin <= *pA) *pA = __builtin_inff();
    if (margin + margin <= *pB) *pB = __builtin_inff();
    return true;
}

/// The cover tests of a view whose occluders may hide the unit; false: the unit is not open in it
bool MeasureCover(ActorUnitView& view, const ActorModelUnitA& unit, const UnitBounds& b, f32 lodFar2, u8 occluding,
                  ViewScan& scan) {
    const ActorModelUnitParam* pParam = GetParam(unit);
    const auto& m = view.cameraMatrix;
    if (pParam != nullptr && (*GetParamRotatedCenter(pParam) & 1) != 0) {
        const nn::util::Float3& c = b.center;
        if (IsUnset(view.previousPosition.x)) view.previousPosition = {0.0f, 0.0f, 0.0f};
        const nn::util::Float3& pp = view.previousPosition;
        const f32 d2 = (pp.z - c.z) * (pp.z - c.z) + (pp.y - c.y) * (pp.y - c.y) + (pp.x - c.x) * (pp.x - c.x);
        if ((view.isOccluding & 1) == 0 && d2 < lodFar2) return false;
        if (view.hasCamera != 1) return true;
        if (1.3f <= b.radius / (view.projectionScale * __builtin_sqrtf(d2))) return false;
        const f32 margin = b.radius - 0.01f;
        f32 z = m[2][3] + c.x * m[2][0] + c.y * m[2][1];
        if (-(m[2][2] * c.z) - z < view.coverNear - margin) return false;
        z += c.z * m[2][2];
        if (view.coverFar < -(z + margin)) return false;
        const f32 x = m[0][3] + c.x * m[0][0] + c.y * m[0][1] + c.z * m[0][2];
        const f32 y = m[1][3] + c.x * m[1][0] + c.y * m[1][1] + c.z * m[1][2];
        f32 a, far, scale;
        if (!MeasureSphere(view, margin, x, y, z, &a, &far, &scale)) return false;
        scan.cover = Max(scan.cover, a);
        scan.coverFar = Max(scan.coverFar, far);
        scan.coverScale = Max(scan.coverScale, scale);
        return true;
    }
    const nn::util::Float3& c = b.boxCenter;
    if ((occluding & 1) == 0 && !IsUnset(view.previousPosition.x)) {
        const f32 dx = view.previousPosition.x - c.x;
        const f32 dy = view.previousPosition.y - c.y;
        const f32 dz = view.previousPosition.z - c.z;
        if (dx * dx + dy * dy + dz * dz < lodFar2) return false;
    }
    if (view.hasCamera != 1) return true;
    const auto camera = [&](f32 y, nn::util::Float3* pOut) {
        pOut->x = m[0][2] * c.z + m[0][0] * c.x + y * m[0][1] + m[0][3];
        pOut->y = m[1][2] * c.z + m[1][0] * c.x + y * m[1][1] + m[1][3];
        pOut->z = m[2][2] * c.z + m[2][0] * c.x + y * m[2][1] + m[2][3];
    };
    if (b.width + b.width <= b.height) {
        // a tall box: two spheres of its width, at its top and its bottom
        const f32 margin = b.width - 0.01f;
        const f32 offset = (b.height * 0.5f - b.width) - 0.01f;
        f32 upperA = 0.0f, upperFar = 0.0f, upperScale = 0.0f;
        bool isUpperIn = false;
        nn::util::Float3 v;
        camera(c.y + offset, &v);
        if (!(-v.z < view.coverNear - margin) && !(view.coverFar < -(v.z + margin))) {
            isUpperIn = MeasureSphere(view, margin, v.x, v.y, v.z, &upperA, &upperFar, &upperScale);
            if (!isUpperIn) upperA = upperFar = upperScale = 0.0f;
        }
        f32 lowerA = 0.0f, lowerFar = 0.0f, lowerScale = 0.0f;
        camera(c.y - offset, &v);
        bool isLowerIn = false;
        if (!(-v.z < view.coverNear - margin) && !(view.coverFar < -(v.z + margin))) {
            isLowerIn = MeasureSphere(view, margin, v.x, v.y, v.z, &lowerA, &lowerFar, &lowerScale);
            if (!isLowerIn) lowerA = lowerFar = lowerScale = 0.0f;
        }
        if (!isLowerIn && !isUpperIn) return false;
        scan.cover = upperA <= lowerA ? Max(lowerA, scan.cover) : Max(upperA, scan.cover);
        scan.coverFar = upperFar <= lowerFar ? Max(lowerFar, scan.coverFar) : Max(upperFar, scan.coverFar);
        scan.coverScale = upperScale <= lowerScale ? Max(lowerScale, scan.coverScale) : Max(upperScale, scan.coverScale);
        return true;
    }
    const f32 margin = b.height * 0.5f - 0.01f;
    nn::util::Float3 v;
    camera(c.y, &v);
    if (-v.z < view.coverNear - margin) return false;
    if (!(-(v.z + margin) <= view.coverFar)) return false;
    f32 a, far, scale;
    if (!MeasureSphere(view, margin, v.x, v.y, v.z, &a, &far, &scale)) return false;
    scan.cover = Max(a, scan.cover);
    scan.coverFar = Max(far, scan.coverFar);
    scan.coverScale = Max(scale, scan.coverScale);
    return true;
}

/// The unit against the job's views: the nearest distance, the near tests, the LOD and visibility classes, its cover
ViewScan ScanViews(ActorModelUnitJob& job, const ActorModelUnitA& unit, const UnitBounds& b, f32 nearDistance) {
    ViewScan scan;
    const ActorModelUnitParam* pParam = GetParam(unit);
    const nn::util::Float3& c = b.center;
    const f32 r = b.radius;
    const f32 lodNear = unit.lodNearDistance;
    for (ActorUnitViewNode* pNode = job.views.pNext; pNode != &job.views; pNode = pNode->pNext) {
        ActorUnitView& view = *ActorUnitView::FromNode(pNode);
        f32 d2 = 0.0f;
        if (!IsUnset(view.position.x)) {
            const f32 dx = view.position.x - c.x;
            const f32 dy = view.position.y - c.y;
            const f32 dz = view.position.z - c.z;
            d2 = dx * dx + dy * dy + dz * dz;
            f32 nearest = d2;
            if (scan.nearest2 <= d2 && !IsUnset(scan.nearest2)) nearest = scan.nearest2;
            scan.nearest2 = IsUnset(nearest) ? 0.0f : nearest;
        }
        if (0.0f < nearDistance && view.hasViewMatrix == 1) {
            const nn::util::Float3 v = ToView(view, c);
            if (view.nearZ - nearDistance <= -v.z && -v.z - nearDistance <= view.farZ) {
                scan.isAllNear = scan.isAllNear && nearDistance <= MaxNearPlane(view, v);
            }
        }
        if (pParam == nullptr || *GetParamDistanceLod(pParam) != 1) continue;
        if (nn::util::HasAny(job.mode, ActorUnitJobMode::NoDistanceLod)) {
            scan.isOpen = false;
            scan.lodClass = 5;
            scan.visibility = 3;
            continue;
        }
        if ((static_cast<u64>(unit.flags) & UnitFlag::NoDistanceLod) != 0) {
            scan.lodClass = 1;
            scan.visibility = 1;
            continue;
        }
        const f32 lodDistance = *GetParamLodDistance(pParam);
        const f32 step = *GetParamLodDistance(pParam);
        const f32 steps = static_cast<f32>(*GetParamLodSteps(pParam));
        const f32 lodFar2 = (lodDistance + r) * (lodDistance + r);
        u8 lod = 5;
        if (lodFar2 <= d2 && scan.lodClass != 5) {
            lod = 4;
            const f32 mid = r + step * steps;
            if (mid * mid <= d2 && scan.lodClass != 4) {
                lod = 3;
                f32 near2 = lodNear * lodNear;
                if (near2 <= d2 && scan.lodClass != 3) {
                    near2 *= 4.0f;
                    bool isCloser = true;
                    if (scan.lodClass != 2) isCloser = !__builtin_isnan(d2) && !__builtin_isnan(near2) && d2 < near2;
                    lod = isCloser ? 2 : 1;
                }
            }
        }
        scan.lodClass = lod;
        u8 occluding;
        if (view.hasViewMatrix == 1) {
            const nn::util::Float3 v = ToView(view, c);
            const bool isOut = -v.z < view.nearZ - r || view.farZ < -v.z - r || r <= MaxNearPlane(view, v);
            if (isOut) {
                if (scan.visibility != 3) scan.visibility = 1;
            } else {
                scan.visibility = 3;
            }
            occluding = view.isOccluding;
            if (!scan.isOpen || (isOut && (occluding & 1) != 0)) {
                scan.isOpen = false;
                continue;
            }
        } else {
            if (!scan.isOpen) continue;
            occluding = view.isOccluding;
        }
        if ((lodFar2 <= d2 || (occluding & 1) == 0) && unit.pQuery != nullptr) {
            scan.isOpen = MeasureCover(view, unit, b, lodFar2, occluding, scan);
        } else {
            scan.isOpen = false;
        }
    }
    return scan;
}

// ---- the LOD -----------------------------------------------------------------------------------------------------

ActorAttachmentState* GetAttachmentState(const ActorFadeOwner& actor, s32 index) {
    const ActorAttachment* pAttachment = actor.pAttachments[index];
    return pAttachment != nullptr ? pAttachment->pState : nullptr;
}

/// The extra attachments (+0xc9) unless they are not set apart
u8 GetExtraMask(const ActorModelUnitA& unit) {
    return (static_cast<u64>(unit.flags) & UnitFlag::LodSameAsExtra) != 0 ? 0 : unit.extraAttachmentMask;
}

/// The unit's LOD and its attachments' LOD periods (those of the mask; the others 1 when it asks; the extra ones the
/// extra LOD when it is coarser), when something changed
void SetLod(ActorModelUnitA& unit, u8 lod, bool isForced) {
    ActorFadeOwner& actor = GetActor(unit);
    const u64 flags = static_cast<u64>(unit.flags);
    const bool isSame = (flags & UnitFlag::LodSameAsExtra) != 0;
    const u8 extra = GetExtraMask(unit);
    const bool isSet = (flags & UnitFlag::LodSet) != 0;
    const bool isNeeded = (flags & UnitFlag::LodDirty) != 0 || (isForced ? !isSet : isSet != isSame) || unit.lod != lod;
    if (isNeeded) {
        unit.lod = lod;
        const u8 mask = unit.attachmentMask;
        for (s32 i = 0; i < 4; ++i) {
            if (((mask >> i) & 1) != 0) {
                if (ActorAttachmentState* pState = GetAttachmentState(actor, i)) pState->lodPeriod = lod;
            }
        }
        if ((flags & UnitFlag::AllAttachments) != 0) {
            for (s32 i = 0; i < 4; ++i) {
                if (((mask >> i) & 1) == 0) {
                    if (ActorAttachmentState* pState = GetAttachmentState(actor, i)) pState->lodPeriod = 1;
                }
            }
        }
        const u8 extraLod = unit.extraLod;
        if (!isForced && lod != 0 && extra != 0 && lod <= static_cast<u8>(extraLod - 1)) {
            for (s32 i = 0; i < 4; ++i) {
                if (((extra >> i) & 1) != 0) {
                    if (ActorAttachmentState* pState = GetAttachmentState(actor, i)) pState->lodPeriod = extraLod;
                }
            }
        }
    }
    unit.flags = static_cast<ActorUnitFlag>((static_cast<u64>(unit.flags) & ~UnitFlag::LodBits) | (isForced ? UnitFlag::LodSet : (isSame ? UnitFlag::LodSet : 0)));
}

/// Whether the attachments of the mask are due this frame (their period's step: a period of 0 never is)
struct AttachmentsDue {
    bool areOthersDue;   // attachments 1..3
    bool isFirstLate;    // attachment 0 of the mask is there and not due
};
AttachmentsDue CheckDue(const ActorFadeOwner& actor, u8 mask) {
    const u32 frame = gsys::s_pThreadSystem->frame + 1;
    const auto isDue = [frame](const ActorAttachmentState& state) {
        const u8 period = state.lodPeriod;
        if (period == 0) return false;
        if (period == 1) return true;
        return (frame - state.lodPhase) % period == 0;
    };
    AttachmentsDue due{true, false};
    for (s32 i = 1; i < 4; ++i) {
        if (((mask >> i) & 1) == 0) continue;
        const ActorAttachmentState* pState = GetAttachmentState(actor, i);
        if (pState != nullptr && !isDue(*pState)) due.areOthersDue = false;
    }
    if ((mask & 1) != 0) {
        const ActorAttachmentState* pState = GetAttachmentState(actor, 0);
        due.isFirstLate = pState != nullptr && !isDue(*pState);
    }
    return due;
}

/// The LOD request is out (once) until the attachments are due; held: the first attachment steps each frame meanwhile
void WaitLod(ActorModelUnitA& unit, bool isHeld) {
    ActorFadeOwner& actor = GetActor(unit);
    if ((static_cast<u16>(unit.wants2) & Wants_LodWait) == 0) {
        if (unit.pLodRequests != nullptr) {
            const ActorLodRequest hash = ActorLodRequest::Lod;
            AddLodRequest(unit.pLodRequests, &hash);
        }
        unit.wants2 = static_cast<ActorUnitWant>(static_cast<u16>(unit.wants2) | Wants_LodWait);
        nn::os::AtomicRef<u32>(actor.flags4a8).fetch_or(ActorFlag_LodWait, nn::os::MemoryOrder_Relaxed);
    }
    if (isHeld && (actor.flags4a8 & ActorFlag_LodHold) != 0) {
        if (ActorAttachmentState* pState = GetAttachmentState(actor, 0)) pState->lodPeriod = 1;
        unit.flags = static_cast<ActorUnitFlag>(static_cast<ActorUnitFlag>(static_cast<u64>(static_cast<u64>(unit.flags)) | (UnitFlag::LodHeld)));
    }
}

void FinishLod(ActorModelUnitA& unit) {
    const u8 extra = GetExtraMask(unit);
    if (unit.lod == 0) {
        WaitLod(unit, (unit.attachmentMask & 1) != 0);
        return;
    }
    if (extra != 0 && unit.extraLod == 0) {
        WaitLod(unit, (extra & 1) != 0);
        return;
    }
    if (extra == 0 && unit.lod == 1) {
        unit.wants2 = static_cast<ActorUnitWant>(static_cast<u16>(unit.wants2) & ~Wants_LodWait);
        return;
    }
    const AttachmentsDue due = CheckDue(GetActor(unit), unit.attachmentMask | extra);
    if (due.areOthersDue && !due.isFirstLate) {
        unit.wants2 = static_cast<ActorUnitWant>(static_cast<u16>(unit.wants2) & ~Wants_LodWait);
        return;
    }
    WaitLod(unit, due.isFirstLate);
}

/// The cull distance as the parameter's mode scales it by the actor's scale
f32 ScaleCullDistance(f32 distance, s32 mode, const nn::util::Float3& s) {
    const f32 largest = Max(Max(s.x, s.y), s.z);
    const f32 length = __builtin_sqrtf(s.x * s.x + s.y * s.y + s.z * s.z);
    const auto clamp = [](f32 v, f32 limit) { return v <= limit ? v : limit; };
    switch (mode) {
    case 0: return clamp(largest, 100.0f) * distance;
    case 1: return clamp(largest, 10.0f) * distance;
    case 2: return clamp(largest, 2.0f) * distance;
    case 4: return length * distance;
    case 5: return largest + distance;
    case 6: return length + distance;
    case 7: return s.x + s.y + distance;
    case 8: return distance;
    default: return largest * distance;
    }
}

void UpdateLod(ActorModelUnitJob& job, ActorModelUnitA& unit, const ViewScan& scan, f32 nearDistance) {
    const u64 flags = static_cast<u64>(unit.flags);
    const ActorModelUnitParam* pParam = GetParam(unit);
    if (nn::util::HasAny(job.mode, ActorUnitJobMode::ForceLod) || (flags & UnitFlag::HiddenA) != 0 ||
        (flags & UnitFlag::AlwaysShown) != 0) {
        SetLod(unit, 1, true);
        unit.wants2 = static_cast<ActorUnitWant>(static_cast<u16>(unit.wants2) & ~Wants_LodWait);
        return;
    }
    u8 lod;
    if ((flags & (UnitFlag::LodOneA | UnitFlag::LodOneB)) != 0) {
        lod = 1;
    } else if (((flags & UnitFlag::NoCullDistance) == 0 && 0.0f < nearDistance && scan.isAllNear) ||
               (flags & UnitFlag::LodZero) != 0) {
        lod = 0;
    } else {
        bool isNear = false;
        if ((flags & UnitFlag::NoCullDistance) == 0 && pParam != nullptr && (*GetParamNoCullDistance(pParam) & 1) == 0) {
            const f32 cull = *GetParamCullDistance(pParam);
            if (cull <= 0.0f) {
                isNear = true;
            } else if (!IsUnset(scan.nearest2)) {
                const f32 distance = __builtin_sqrtf(scan.nearest2);
                isNear = distance <= ScaleCullDistance(*GetParamCullDistance(pParam), *GetParamCullMode(pParam),
                                                       GetActor(unit).scale);
            }
        }
        if (isNear) {
            lod = 1;
        } else {
            const u32 far = pParam != nullptr ? *GetParamFarLod(pParam) : 0;
            lod = (far == 1 || 0xff < far) ? 2 : static_cast<u8>(far);
        }
    }
    SetLod(unit, lod, false);
    FinishLod(unit);
}

/// The unit's time: the actor's time group's rate of the step (reset or frozen once by its flags)
void UpdateTime(ActorModelUnitA& unit) {
    ActorFadeOwner& actor = GetActor(unit);
    if ((static_cast<u64>(unit.flags) & UnitFlag::TimeFrozen) == 0) {
        const gsys::FrameTimer& timer = *gsys::s_pFrameTimer;
        const u8 group = actor.GetTimeGroup();
        const f32 rate = timer.groupRates[group < gsys::FrameTimer::GroupCount ? group : 0].rate;
        const f32 base = (static_cast<u64>(unit.flags) & UnitFlag::TimeReset) != 0 ? 0.0f : unit.time;
        unit.time = base + rate * timer.stepRatio * timer.groupScale;
        unit.flags = static_cast<ActorUnitFlag>(static_cast<ActorUnitFlag>(static_cast<u64>(static_cast<u64>(unit.flags)) & (~UnitFlag::TimeReset)));
    } else {
        unit.flags = static_cast<ActorUnitFlag>(static_cast<ActorUnitFlag>(static_cast<u64>(static_cast<u64>(unit.flags)) & (~UnitFlag::TimeFrozen)));
    }
    nn::os::AtomicRef<u32> actorFlags(actor.flags4a8);
    if ((static_cast<u16>(unit.wants2) & Wants_InfluencesActor) != 0) {
        actorFlags.fetch_or(ActorFlag_Influences, nn::os::MemoryOrder_Relaxed);
    } else {
        actorFlags.fetch_and(~ActorFlag_Influences, nn::os::MemoryOrder_Relaxed);
    }
}

// ---- the occlusion query -----------------------------------------------------------------------------------------

/// The query's stages moved on: a ready row read (the first ready one), the issued ones waiting (ready at once when
/// its queue is immediate)
void ReadQueryStages(ActorUnitQuery& query) {
    const ActorQueryFlag original = query.flags;
    query.result = ~0ull;
    query.flags = (original & ~(ActorQueryFlag::Read | ActorQueryFlag::Visible)) | ActorQueryFlag::Visible;
    for (s32 row = 0; row < 3; ++row) {
        ActorQueryStage& stage = query.stages[row];
        const ActorQueryFlag immediate = row == 0 ? original : query.flags;
        if (stage == ActorQueryStage::Issued) {
            stage = nn::util::HasAny(immediate, ActorQueryFlag::Immediate) ? ActorQueryStage::Ready : ActorQueryStage::Waiting;
        } else if (stage == ActorQueryStage::Waiting) {
            stage = ActorQueryStage::Ready;
        } else if (stage == ActorQueryStage::Ready && !nn::util::HasAny(query.flags, ActorQueryFlag::Read)) {
            u64 result = 0;
            gsys::ReadQueryResult(*query.pBlock, result, row, 0);
            query.result = result;
            const ActorQueryFlag kept = result == 0 ? query.flags & ~(ActorQueryFlag::Read | ActorQueryFlag::Visible) : query.flags;
            query.flags = kept | ActorQueryFlag::Read;
            stage = ActorQueryStage::None;
        }
    }
}

/// The query's bounds set and its block pushed to its pipeline's queue (when there is room)
void IssueQuery(ActorUnitQuery& query, const ActorModelUnitA& unit, const UnitBounds& b) {
    const ActorModelUnitParam* pParam = GetParam(unit);
    ActorQueryBounds* pBounds = reinterpret_cast<ActorQueryBounds*>(query.pBlock)->Cast(
        static_cast<const ActorTypeObject*>(engine::MakeTypeObject(pActorQueryBoundsType, pActorQueryBoundsTypeVtable)));
    if (pParam == nullptr || *GetParamRotatedCenter(pParam) != 1) {
        pBounds->center = b.boxCenter;
        pBounds->radius = b.width;
        pBounds->height = b.height;
    } else {
        pBounds->center = b.center;
        pBounds->radius = b.radius;
        pBounds->height = b.radius + b.radius;
    }
    const gsys::RmRoot& root = *gsys::s_pRmRoot;
    const u32 index = query.queue < static_cast<u32>(root.pipelineCount) ? query.queue : 0;
    ActorQueryQueue* pQueue = reinterpret_cast<const ActorQueryPipeline*>(root.ppMainScene)[index].pQueue;
    nn::os::AtomicRef<s32> count(pQueue->count);
    s32 at = count.load(nn::os::MemoryOrder_Relaxed);
    do {
        if (pQueue->capacity <= at) return;
    } while (!count.compare_exchange_weak(at, at + 1, nn::os::MemoryOrder_Relaxed, nn::os::MemoryOrder_Relaxed));
    pQueue->ppBlocks[at] = query.pBlock;
    query.flags = (query.flags & ~ActorQueryFlag::Immediate) |
                  (pQueue->isImmediate == 1 ? ActorQueryFlag::Immediate : ActorQueryFlag{});
    const gsys::QueryBlock& block = *query.pBlock;
    const u32 next = block.row + 1u;
    query.stages[block.rowCount != 0 ? next % block.rowCount : next] = ActorQueryStage::Issued;
}

/// The coverage hold: a query read not visible keeps the unit's last visible frame for up to 11 frames while its
/// cover stays (within 0.05)
void UpdateCoverHold(ActorModelUnitJob& job, ActorModelUnitA& unit, const ViewScan& scan) {
    const ActorUnitQuery& query = *unit.pQuery;
    const auto isKept = [&scan](f32 value, f32 last) { return value <= last || (value - last) * scan.coverScale <= kCoverStill; };
    if (!nn::util::HasAny(job.mode, ActorUnitJobMode::NoQueryHold) && isKept(scan.cover, unit.coverA) &&
        isKept(scan.coverFar, unit.coverB)) {
        if (!nn::util::HasAny(query.flags, ActorQueryFlag::Read)) return;
        const bool isVisible = nn::util::HasAny(query.flags, ActorQueryFlag::Visible);
        constexpr u64 kHolds = UnitFlag::QueryPhase | UnitFlag::QueryVisible;
        if (!isVisible && (static_cast<u64>(unit.flags) & kHolds) == kHolds && unit.queryHoldCount < 11) {
            unit.queryFrame = 0;
            ++unit.queryHoldCount;
        } else {
            unit.queryFrame = job.frame;
            unit.queryHoldCount = 0;
            unit.flags = static_cast<ActorUnitFlag>((static_cast<u64>(unit.flags) & ~UnitFlag::QueryVisible) | (isVisible ? UnitFlag::QueryVisible : 0));
        }
        return;
    }
    unit.queryFrame = 0;
    unit.queryHoldCount = 0;
}

/// The unit's occlusion query (a unit of the distance LOD): issued when its cover was measured, its rows read, and
/// the visibility class kept a frame or two after the query last saw it
void UpdateQuery(ActorModelUnitJob& job, ActorModelUnitA& unit, const UnitBounds& b, ViewScan& scan) {
    if (!nn::util::HasAny(job.mode, ActorUnitJobMode::NoDistanceLod) && unit.pQuery != nullptr && b.width != 0.0f) {
        ActorUnitQuery& query = *unit.pQuery;
        const bool isReadOnly = (static_cast<u64>(unit.flags) & UnitFlag::QueryEachFrame) != 0 || !scan.isOpen;
        if (!isReadOnly) IssueQuery(query, unit, b);
        ReadQueryStages(query);
        UpdateCoverHold(job, unit, scan);
        if (!isReadOnly) {
            unit.coverA = scan.cover;
            unit.coverB = scan.coverFar;
            unit.flags = static_cast<ActorUnitFlag>((static_cast<u64>(unit.flags) & ~UnitFlag::QueryPhase) | (static_cast<u64>(job.queryPhase & 1) << 58));
        } else if ((static_cast<u64>(unit.flags) & UnitFlag::QueryEachFrame) != 0) {
            return;
        }
    }
    if (scan.visibility == 3 && scan.lodClass != 5) {
        const bool isSeen = (static_cast<u64>(unit.flags) & UnitFlag::QueryVisible) != 0 || 2 < job.frame - unit.queryFrame;
        scan.visibility = isSeen ? 3 : 2;
    }
}

/// Whether the unit may be among the nearest of its category
bool IsRankable(const ActorModelUnitA& unit) {
    const u64 flags = static_cast<u64>(unit.flags);
    if ((flags & UnitFlag::Ranked) == 0) return false;
    const ActorModelUnitParam* pParam = GetParam(unit);
    if (pParam != nullptr && (*GetParamUnranked(pParam) & 1) != 0) return false;
    if ((flags & UnitFlag::Stepped) != 0) return false;
    ActorFadeOwner& actor = GetActor(unit);
    if (!actor.IsAwake()) return false;
    if ((actor.flags464 & (1u << 5)) != 0 || actor.state == ActorState::Deleting) return false;
    return unit.pLodRequests == nullptr || (unit.pLodRequests->flags & (1u << 6)) == 0;
}

u32 GetRankCategory(const ActorModelUnitA& unit) {
    const ActorModelUnitParam* pParam = GetParam(unit);
    if (pParam == nullptr) return 0;
    const u32 category = static_cast<u32>(*GetParamRankCategory(pParam));
    return category < ActorModelUnitJob::RankCategoryCount ? category : 0;
}

/// One unit's step
void UpdateUnit(ActorModelUnitJob& job, ActorModelUnitA& unit, ActorUnitList (&lists)[3],
                ActorUnitRank (&ranks)[ActorModelUnitJob::RankCategoryCount]) {
    ActorModelUnitA* pRoot = nullptr;
    const bool hasRoot = UpdateRoot(unit, &pRoot);
    UpdateShownState(unit);

    bool isLooked = true;
    if (job.pFilter != nullptr && !job.pFilter->IsLookedAt(&unit)) {
        isLooked = false;
    } else {
        const ActorModelUnitParam* pParam = GetParam(unit);
        const UnitBounds bounds = CalcBounds(unit);
        const f32 nearDistance = pParam != nullptr ? *GetParamNearDistance(pParam) : 0.0f;
        ViewScan scan = ScanViews(job, unit, bounds, nearDistance);
        UpdateLod(job, unit, scan, nearDistance);
        UpdateTime(unit);
        if (pParam != nullptr && *GetParamDistanceLod(pParam) == 1) UpdateQuery(job, unit, bounds, scan);
        unit.lodClass = scan.lodClass;
        unit.hiddenKind = scan.visibility;
        unit.distance2 = scan.nearest2;
    }

    if (isLooked && IsRankable(unit)) {
        ActorUnitRank& rank = ranks[GetRankCategory(unit)];
        InsertRanked(rank, unit, [](const ActorModelUnitA& ranked) { return (static_cast<u64>(ranked.flags) & UnitFlag::HiddenB) != 0; });
    }

    unit.listNode = {};
    ActorUnitList& list = !hasRoot ? lists[2] : ((pRoot == nullptr || (static_cast<u64>(pRoot->flags) & UnitFlag::RootKeeps) == 0) ? lists[1] : lists[0]);
    PushFront(list, unit);
}

}  // namespace

void UpdateActorModelUnits(ActorModelUnitJob& job) {
    nn::os::AtomicRef<s32> active(job.activeCount);
    active.fetch_add(1, nn::os::MemoryOrder_Relaxed);
    const ActorUnitStackNode* pEnd =
        reinterpret_cast<const ActorModelUnitA*>(job.pFirstUnitNode - job.unitNodeOffset)->stackNode.pMark;

    ActorModelUnitA* pUnit = PopUnit(job, pEnd);
    if (pUnit != nullptr) {
        ActorUnitList lists[3];
        for (ActorUnitList& list : lists) InitList(list);
        // the thread's own nearest units (the first category keeps six, the others one), merged into the job's
        ActorUnitRank ranks[ActorModelUnitJob::RankCategoryCount] = {};
        for (s32 i = 0; i < ActorModelUnitJob::RankCategoryCount; ++i) ranks[i].capacity = i == 0 ? ActorUnitRank::Capacity : 1;

        while (pUnit != nullptr) {
            ActorModelUnitA* pNext = PopUnit(job, pEnd);
            UpdateUnit(job, *pUnit, lists, ranks);
            pUnit = pNext;
        }

        nn::os::LockMutex(&job.mutex);
        for (s32 i = 0; i < 3; ++i) AppendUnitList(&job.lists[i], &lists[i]);
        for (const ActorUnitRank& local : ranks) {
            const s32 count = local.count < ActorUnitRank::Capacity ? local.count : ActorUnitRank::Capacity;
            for (s32 i = 0; i < count; ++i) {
                ActorModelUnitA& unit = *local.pUnits[i];
                ActorUnitRank& rank = job.ranks[GetRankCategory(unit)].rank;
                InsertRanked(rank, unit, [&rank](const ActorModelUnitA& ranked) {
                    return CallRankInverts(static_cast<engine::GuestCode>(rank.invertsKey), &ranked);
                });
            }
        }
        nn::os::UnlockMutex(&job.mutex);
    }

    if (active.fetch_sub(1, nn::os::MemoryOrder_AcqRel) == 1) {
        nn::os::AtomicRef<u8>(job.isBusy).store(0, nn::os::MemoryOrder_Release);
        engine::AtomicNotifyAll(&job.isBusy);
    }
}

}  // namespace game
