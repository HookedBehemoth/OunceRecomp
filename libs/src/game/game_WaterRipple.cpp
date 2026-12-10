#include "game/game_WaterRipple.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_PushQueues.h"
#include "gsys/gsys_SceneJobs.h"
#include "nn/os/os_Mutex.h"

namespace game {

namespace {

constexpr f32 kDefaultMinExtent = 0.05f;
constexpr f32 kMaxSphereRadius = 2000.0f;
constexpr f32 kMinFluidColliderRadius = 1.5f;
constexpr f32 kBoxExtentMargin = 0.001f;
constexpr f32 kBoxToleranceEpsilon = 1.1920929e-7f;   // 0x34000000

struct ActorColliderBody {
    u8 reserved00[0x20] = {};
    const ColliderComponent* pCollider = nullptr;   // +0x20
};
static_assert(NN_OFFSETOF(ActorColliderBody, pCollider) == 0x20);

struct ActorPhysicsLink {
    u8 reserved00[0x50] = {};
    const ActorColliderBody* pBody = nullptr;       // +0x50
};
static_assert(NN_OFFSETOF(ActorPhysicsLink, pBody) == 0x50);

struct ActorBase {
    u8 reserved00[0x270] = {};
    const ActorPhysicsLink* pPhysics = nullptr;     // +0x270
};
static_assert(NN_OFFSETOF(ActorBase, pPhysics) == 0x270);

const ColliderComponent* GetActorCollider(const void* pActor) {
    if (pActor == nullptr) return nullptr;
    const ActorPhysicsLink* pSub270 = static_cast<const ActorBase*>(pActor)->pPhysics;
    if (pSub270 == nullptr) return nullptr;
    const ActorColliderBody* pSub50 = pSub270->pBody;
    if (pSub50 == nullptr) return nullptr;
    return pSub50->pCollider;
}

/// The physics system's world (*[g_84c9df00] +0xc0), whose values the shapes read; null before there is one
const gsys::PhysicsConfig* GetPhysicsConfig() {
    const auto* pSystem = static_cast<const u8*>(engine::pPhysicsSystem);
    if (pSystem == nullptr) return nullptr;
    return *reinterpret_cast<const gsys::PhysicsConfig* const*>(pSystem + 0xc0);
}

f32 GetMinSphereRadius() {
    if (const gsys::PhysicsConfig* pConfig = GetPhysicsConfig()) return pConfig->minSphereRadius;
    return kDefaultMinExtent;
}

f32 GetBoxTolerance() {
    if (const gsys::PhysicsConfig* pConfig = GetPhysicsConfig()) return pConfig->boxTolerance;
    return kDefaultMinExtent;
}

nn::util::Float3 ScaleVec(const nn::util::Float3& v, f32 s) { return {v.x * s, v.y * s, v.z * s}; }

nn::util::Float3 TransformPoint(const nn::util::MatrixRowMajor4x3f& m, const nn::util::Float3& p) {
    return {
        std::fma(p.z, m.m[0][2], std::fma(p.y, m.m[0][1], std::fma(p.x, m.m[0][0], m.m[0][3]))),
        std::fma(p.z, m.m[1][2], std::fma(p.y, m.m[1][1], std::fma(p.x, m.m[1][0], m.m[1][3]))),
        std::fma(p.z, m.m[2][2], std::fma(p.y, m.m[2][1], std::fma(p.x, m.m[2][0], m.m[2][3]))),
    };
}

/// The point through the matrix, its terms added x, z, y (the sphere's and the box's order)
nn::util::Float3 TransformPointXZY(const nn::util::MatrixRowMajor4x3f& m, const nn::util::Float3& p) {
    return {
        std::fma(p.y, m.m[0][1], std::fma(p.z, m.m[0][2], std::fma(p.x, m.m[0][0], m.m[0][3]))),
        std::fma(p.y, m.m[1][1], std::fma(p.z, m.m[1][2], std::fma(p.x, m.m[1][0], m.m[1][3]))),
        std::fma(p.y, m.m[2][1], std::fma(p.z, m.m[2][2], std::fma(p.x, m.m[2][0], m.m[2][3]))),
    };
}

f32 Length(const nn::util::Float3& v) { return std::sqrt(std::fma(v.z, v.z, std::fma(v.y, v.y, v.x * v.x))); }

/// The length in the horizontal plane
f32 LengthXZ(f32 x, f32 z) { return std::sqrt(std::fma(z, z, x * x)); }

/// math_vec3_normalize: zero for (almost) no length; an infinite length scaled down first
nn::util::Float3 Normalize(nn::util::Float3 v) {
    constexpr f32 kLeastLength = 9.094947e-14f;   // g_83e604ac
    constexpr f32 kRescale = 3.1298223e-20f;      // g_83e60ccc
    f32 len = Length(v);
    if (len <= kLeastLength) return {0.0f, 0.0f, 0.0f};
    if (len == std::numeric_limits<f32>::infinity()) {
        v = {v.x * kRescale, v.y * kRescale, v.z * kRescale};
        len = Length(v);
    }
    const f32 inv = 1.0f / len;
    return {inv * v.x, inv * v.y, inv * v.z};
}

f32 ClampSphereRadius(f32 r, f32 minRadius) {
    f32 clamped = r < minRadius ? minRadius : r;
    if (clamped > kMaxSphereRadius) clamped = kMaxSphereRadius;
    if (!std::isfinite(clamped)) clamped = 1.0f;
    return clamped;
}

nn::util::Float3 CalcBoxHalfExtents(const ColliderShape& shape) {
    constexpr usize kBoxRadiusVirtualIndex = 7;   // vtable +0x38
    f32 radius;
    if (shape.ppVtable[kBoxRadiusVirtualIndex] == GetDefaultBoxRadiusCode()) {
        const f32 raw = shape.pointB.x;
        const f32 scaled = std::fabs(raw - GetBoxTolerance()) <= kBoxToleranceEpsilon ? raw : raw * shape.scale;
        radius = ClampSphereRadius(scaled, GetMinSphereRadius());
    } else {
        radius = engine::CallVirtual<f32>("box_shape_radius", kBoxRadiusVirtualIndex, &shape);
    }
    const f32 margin = radius + kBoxExtentMargin;
    const nn::util::Float3 half = ScaleVec(shape.pointA, shape.scale);
    return {
        margin > half.x ? margin : half.x,
        margin > half.y ? margin : half.y,
        margin > half.z ? margin : half.z,
    };
}

}  // namespace

ColliderGroup* ColliderComponent::FindGroup(const char* pName) { return FindColliderGroup(*this, pName); }

void AtkRippleTracker::Update() {
    auto* pCollider = const_cast<ColliderComponent*>(GetActorCollider(pActor));
    if (pCollider == nullptr) return;
    const ColliderGroup* pGroup = pCollider->FindGroup("Atk");
    if (pGroup == nullptr || pGroup->count < 1) return;

    const s32 count = std::min(pGroup->count, MaxSegments);
    for (s32 i = 0; i < count; ++i) {
        gsys::PhysicsBody& body = *pGroup->pEntries[i].pBody;
        AtkRippleSegment& segment = segments[i];
        if ((body.flags & gsys::PhysicsBody::Flag_Unk15) == 0) {
            segment.needsReset = 1;
            continue;
        }

        nn::os::LockMutex(&body.mutex);
        const auto* pShape = reinterpret_cast<const ColliderShape*>(body.pShape);
        nn::os::UnlockMutex(&body.mutex);
        if (pShape == nullptr) {
            segment.needsReset = 0;
            continue;
        }

        const nn::util::Float3 prevStart = segment.start;
        const nn::util::Float3 prevEnd = segment.end;
        constexpr usize kShapeKindVirtualIndex = 2;   // vtable +0x10
        const s32 kind = engine::CallVirtual<s32>("physics_shape_kind", kShapeKindVirtualIndex, pShape);

        if (kind == gsys::PhysicsShape::Kind_Capsule) {
            segment.start = TransformPoint(body.matrix, ScaleVec(pShape->pointA, pShape->scale));
            segment.end = TransformPoint(body.matrix, ScaleVec(pShape->pointB, pShape->scale));
        } else if (kind == gsys::PhysicsShape::Kind_Box) {
            const nn::util::Float3 center = ScaleVec({pShape->pointB.y, pShape->pointB.z, pShape->boxCenterZ}, pShape->scale);
            const nn::util::Float3 halfExtents = CalcBoxHalfExtents(*pShape);
            segment.start = TransformPointXZY(body.matrix, {center.x, center.y - halfExtents.z, center.z});
            segment.end = TransformPointXZY(body.matrix, {center.x, halfExtents.z + center.y, center.z});
        } else if (kind == gsys::PhysicsShape::Kind_Sphere) {
            const nn::util::Float3 center = ScaleVec(pShape->pointA, pShape->scale);
            const f32 r = ClampSphereRadius(pShape->pointB.x * pShape->scale, GetMinSphereRadius());
            segment.start = TransformPointXZY(body.matrix, {center.x, center.y - r, center.z});
            segment.end = TransformPointXZY(body.matrix, {center.x, r + center.y, center.z});
        }

        if ((segment.needsReset & 1) != 0) {
            segment.needsReset = 0;
            continue;
        }

        const nn::util::Float3 avgDelta{
            ((segment.start.x - (prevStart.x + prevEnd.x)) + segment.end.x) * 0.5f,
            ((segment.start.y - (prevStart.y + prevEnd.y)) + segment.end.y) * 0.5f,
            ((segment.start.z - (prevStart.z + prevEnd.z)) + segment.end.z) * 0.5f,
        };
        const f32 speed = Length(avgDelta);
        const f32 dt = gsys::GetFrameStep();
        const f32 rate = (speed + speed) / dt;
        const nn::util::Float3 dir = Normalize(avgDelta);
        const f32 fluidScale = GetAtkFluidVelocityScale(*pParamHolder->pParam) * rate;
        const nn::util::Float3 fluidVelocity = ScaleVec(dir, fluidScale);

        // The swept radius: the start's and the end's moves in the horizontal plane
        const f32 avgRadius = (LengthXZ(segment.end.x - prevEnd.x, segment.end.z - prevEnd.z) +
                               LengthXZ(segment.start.x - prevStart.x, segment.start.z - prevStart.z)) *
                              0.25f;
        const nn::util::Float3 midStart{
            (segment.start.x + prevStart.x) * 0.5f,
            (segment.start.y + prevStart.y) * 0.5f,
            (segment.start.z + prevStart.z) * 0.5f,
        };
        const nn::util::Float3 midEnd{
            (segment.end.x + prevEnd.x) * 0.5f,
            (segment.end.y + prevEnd.y) * 0.5f,
            (segment.end.z + prevEnd.z) * 0.5f,
        };

        if (gsys::RmScene* pScene = GetCurrentScene()) {
            if (pScene->pFluid != nullptr && pScene->pFluid->enabled == 1) {
                gsys::PushFluidCollider(*pScene->pFluid, midStart, midEnd, fluidVelocity, false,
                                        std::fmax(avgRadius, kMinFluidColliderRadius));
            }
            if (pScene->pWaterSurface != nullptr) {
                const nn::util::Float3 waterDir = Normalize({dir.x, 0.0f, dir.z});
                const nn::util::Float3 waterVelocity = ScaleVec(waterDir, rate);
                reinterpret_cast<gsys::WaterPushes*>(pScene->pWaterSurface)
                    ->PushWeapon(midStart, midEnd, waterVelocity, avgRadius);
            }
        }
        segment.needsReset = 0;
    }
}

}  // namespace game
