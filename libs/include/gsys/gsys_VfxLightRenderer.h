#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace nn::vfx {
struct InitContext;
class RendererResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' light renderer resource (vtable g_84b3cd80, from the host heap; gsys_VfxLightRenderer.cpp). Its renderers
/// make a light of the scene for each particle and move it with the particle
nn::vfx::RendererResource* CreateVfxLightResource(nn::vfx::InitContext* pContext);

// ---- the scene's lights (the engine's: not ported) ----

/// A light of the scene's pools: the part the renderer sets for every kind, and what it asks the light. Its kinds: the
/// point light, the spot light, the line light, Navi's light and the light volume (pools 0 to 4)
struct GUEST_CLASS(vt_scene_light_point, vt_scene_light_spot, vt_scene_light_line, vt_scene_light_navi, vt_scene_light_a) VfxLight {
    /// f_831ec450 and the others: the index of the scene's pool the light is from
    GUEST_VIRTUAL(0x30) u32 GetPoolIndex() const;

    u8 reserved000[0xf8];
    u64 unkF8;           // +0xf8: 0
    u8 reserved100[8];
    s32 unk108;          // +0x108: 3
    u8 reserved10c[0x130 - 0x10c];
    u8 intensity130;     // +0x130: 0xff while the set is shown, else 0
    u8 reserved131;
    u8 flags132;         // +0x132: Flag132_*
    u8 flags133;         // +0x133: bit 0: IsValidVolumeFog
};
static_assert(NN_OFFSETOF(VfxLight, unkF8) == 0xf8);
static_assert(NN_OFFSETOF(VfxLight, unk108) == 0x108);
static_assert(NN_OFFSETOF(VfxLight, flags132) == 0x132);

// The kinds of light the renderer moves, each with the game's test of it: its runtime cast (+0x20), which accepts its own
// type alone
struct VfxLightColor {
    u8 reserved00[0x18];
    nn::util::Float3 color;   // +0x18: by its luminance
    f32 alpha;                // +0x24
    f32 luminance;            // +0x28
    f32 radius;               // +0x2c
};
struct GUEST_CLASS(vt_scene_light_point) VfxPointLight : VfxLightColor {
    GUEST_VIRTUAL_IS(0x20, scene_light_point_cast) bool IsKind() const;
    u8 reserved30[0x14c - 0x30];
    u32 flags;                    // +0x14c: bit 0: it moved
    nn::util::Float3 position;    // +0x150
};
struct GUEST_CLASS(vt_scene_light_navi) VfxNaviLight : VfxLightColor {
    GUEST_VIRTUAL_IS(0x20, scene_light_navi_cast) bool IsKind() const;
    u8 reserved30[0x14c - 0x30];
    nn::util::Float3 position;    // +0x14c
    u8 reserved158[0x168 - 0x158];
    f32 attenuationStart;         // +0x168
};
struct GUEST_CLASS(vt_scene_light_spot) VfxSpotLight : VfxLightColor {
    GUEST_VIRTUAL_IS(0x20, scene_light_spot_cast) bool IsKind() const;
    u8 reserved30[0x14c - 0x30];
    nn::util::Float3 position;    // +0x14c
    nn::util::Float3 direction;   // +0x158: unit
    f32 innerAngle;               // +0x164: radians, below the outer one
    f32 outerAngle;               // +0x168
    u32 unk16c;                   // +0x16c: 0
};
struct GUEST_CLASS(vt_scene_light_line) VfxLineLight : VfxLightColor {
    GUEST_VIRTUAL_IS(0x20, scene_light_line_cast) bool IsKind() const;
    u8 reserved30[0x150 - 0x30];
    nn::util::Float3 start;   // +0x150
    nn::util::Float3 end;     // +0x15c
};
struct GUEST_CLASS(vt_scene_light_a) VfxLightVolume {
    GUEST_VIRTUAL_IS(0x20, scene_light_volume_cast) bool IsKind() const;
    u8 reserved000[0x238];
    nn::util::Float3 position;         // +0x238
    nn::util::Float3 rotation;         // +0x244: Euler angles (radians)
    nn::util::Float3 scale;            // +0x250
    nn::util::Float3 amplifierStart;   // +0x25c: AmplifierStartChangeDist
    nn::util::Float3 amplifierEnd;     // +0x268: AmplifierEndChangeDist
    f32 amplifierCoef;                 // +0x274: AmplifierInitAmplifyCoef
    u8 flags;                          // +0x278: bit 0: changed
};
static_assert(NN_OFFSETOF(VfxPointLight, position) == 0x150);
static_assert(NN_OFFSETOF(VfxSpotLight, direction) == 0x158);
static_assert(NN_OFFSETOF(VfxSpotLight, unk16c) == 0x16c);
static_assert(NN_OFFSETOF(VfxLineLight, end) == 0x15c);
static_assert(NN_OFFSETOF(VfxLightVolume, rotation) == 0x244);
static_assert(NN_OFFSETOF(VfxLightVolume, amplifierCoef) == 0x274);
static_assert(NN_OFFSETOF(VfxLightVolume, flags) == 0x278);
static_assert(NN_OFFSETOF(VfxNaviLight, attenuationStart) == 0x168);

/// A pool of the scene's lights of one kind (the scene's EnvBa0::pLightPools)
struct GUEST_CLASS(vt_scene_light_list_a, vt_scene_light_list_c, vt_scene_light_list_b, vt_scene_light_list_d, vt_scene_light_list_e)
    VfxLightPool {
    /// f_831e9f30 and the others: a free light of the pool, null when none is left
    GUEST_VIRTUAL(0x10) VfxLight* Create();
    /// f_80af0f10 and the others: the light back to the pool
    GUEST_VIRTUAL(0x18) void Release(VfxLight* pLight);
};

}  // namespace gsys
