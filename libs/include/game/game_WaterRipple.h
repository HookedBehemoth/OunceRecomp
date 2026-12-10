#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Parameter.h"
#include "gsys/gsys_Water.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {
struct RmScene;
}  // namespace gsys

namespace game {

/// Shape data read by collider water/fluid ripple generation (a gsys::PhysicsShape)
struct ColliderShape : gsys::PhysicsShape {
    const void* const* ppVtable = nullptr;   // +0x00
    u8 reserved08[8] = {};
    f32 scale = 1.0f;                        // +0x10
    u8 reserved14[0xac] = {};
    nn::util::Float3 pointA{};               // +0xc0 (capsule start / sphere center / box half-extents)
    nn::util::Float3 pointB{};               // +0xcc (capsule end / sphereRadius in .x / boxCenter.xy in .yz)
    f32 boxCenterZ = 0.0f;                   // +0xd8 (boxCenter.z)
};
static_assert(NN_OFFSETOF(ColliderShape, scale) == 0x10);
static_assert(NN_OFFSETOF(ColliderShape, pointA) == 0xc0);
static_assert(NN_OFFSETOF(ColliderShape, pointB) == 0xcc);
static_assert(NN_OFFSETOF(ColliderShape, boxCenterZ) == 0xd8);

/// A box shape (Kind_Box): its radius, its default the game's (phys_box_shape_default_radius)
struct GUEST_CLASS(vt_phys_shape_box) BoxColliderShape : ColliderShape {
    /// The radius its half extents are kept at least as large as (less a margin)
    GUEST_VIRTUAL_DEFAULT(0x38, phys_box_shape_default_radius, CalcDefaultRadius) f32 GetRadius() const;
    /// The default: +0xcc (scaled unless it is the physics' box tolerance), clamped as a sphere's radius
    f32 CalcDefaultRadius() const;
};

/// One body of a collider group
struct ColliderGroupEntry {
    u8 reserved00[8] = {};
    gsys::PhysicsBody* pBody = nullptr;   // +0x08
    u8 reserved10[8] = {};
};
static_assert(NN_OFFSETOF(ColliderGroupEntry, pBody) == 0x08);
static_assert(sizeof(ColliderGroupEntry) == 0x18);

/// A named group of physics bodies on an actor's collider component
struct ColliderGroup {
    u8 reserved00[0x10] = {};
    s32 count = 0;                                  // +0x10
    u8 pad14[4] = {};
    const ColliderGroupEntry* pEntries = nullptr;   // +0x18: count of them
};
static_assert(NN_OFFSETOF(ColliderGroup, count) == 0x10);
static_assert(NN_OFFSETOF(ColliderGroup, pEntries) == 0x18);

/// An actor's collider component ([actor+0x270]->+0x50->+0x20)
struct ColliderComponent {
    /// f_806d1e30: finds a collider group by name (e.g. "Atk")
    ColliderGroup* FindGroup(const char* pName);
};

/// Parameter node controlling how strongly attack colliders push fluid
struct AtkRippleParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x34] = {};
    f32 velocityScale = 0.0f;   // +0x5c
    u8 reserved60[0x11] = {};
    u8 ownVelocityScale = 0;    // +0x71
    u8 reserved72[2] = {};
};
static_assert(NN_OFFSETOF(AtkRippleParam, velocityScale) == 0x5c);
static_assert(NN_OFFSETOF(AtkRippleParam, ownVelocityScale) == 0x71);

struct AtkRippleParamHolder {
    u8 reserved00[0x150] = {};
    const AtkRippleParam* pParam = nullptr;   // +0x150
};
static_assert(NN_OFFSETOF(AtkRippleParamHolder, pParam) == 0x150);

/// Previous-frame endpoints of a single collider body for velocity/ripple computation
struct AtkRippleSegment {
    nn::util::Float3 start{};   // +0x00
    nn::util::Float3 end{};     // +0x0c
    u8 needsReset = 0;          // +0x18
    u8 reserved19[3] = {};
};
static_assert(NN_OFFSETOF(AtkRippleSegment, needsReset) == 0x18);
static_assert(sizeof(AtkRippleSegment) == 0x1c);

/// Tracks the player's "Atk" collider bodies and queues water & fluid ripples from their motion (f_82ee19d0)
struct AtkRippleTracker {
    static constexpr s32 MaxSegments = 3;

    u8 reserved00[0x18] = {};
    const void* pActor = nullptr;                        // +0x18
    const AtkRippleParamHolder* pParamHolder = nullptr;  // +0x20
    u8 reserved28[0xf8] = {};
    AtkRippleSegment segments[MaxSegments];              // +0x120

    GUEST_REPLACE(player_atk_ripple_update) void Update();
};
static_assert(NN_OFFSETOF(AtkRippleTracker, pActor) == 0x18);
static_assert(NN_OFFSETOF(AtkRippleTracker, pParamHolder) == 0x20);
static_assert(NN_OFFSETOF(AtkRippleTracker, segments) == 0x120);

/// Engine helpers implemented by hrhost
GUEST_CALL(phys_collider_group_find) ColliderGroup* FindColliderGroup(ColliderComponent& component, const char* pName);
f32 GetAtkFluidVelocityScale(const AtkRippleParam& param);
gsys::RmScene* GetCurrentScene();

}  // namespace game
