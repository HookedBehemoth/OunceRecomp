// Verified against 0x80494700 .. 0x8049972c (the offsets, widths and strides the update uses) by line on 2026-11-27:
//   0 deviations fixed (on the literal form, hr/port/env_types.h, env_param_walk.h, env_param_handle.h; this file is
//   its readability pass, object code identical: work/handover/tools/port_neutral.py)
//
// The inputs and outputs of the environment update (scene_env_procedural_update 0x80494700, env/env_update.h), as
// structs at the engine offsets.
//
// Fields: each struct's engine part is laid out at the guest offsets (the guest object's first bytes, so a copy of
// guest memory fills it), with the engine pointers it holds as host members after it (named for the guest offset
// they mirror). The engine fields are Raw<T>: the value's bytes, read and written through memcpy. The literal form
// addressed these objects as byte images through memcpy; plain typed fields let the compilers' type-based alias
// analysis reorder and merge the loads and stores (measured: the object code changes), Raw<T> keeps the accesses
// char-typed, so the code stays the literal form's. The unread space is unk_<offset> bytes. Record arrays keep
// the host stride of the literal form (alignas(16): a 0x74-byte record is 0x80 apart here).
//
// Owners: Scene (a0 of the update) game logic (scene_env_wm_apply 0x803da7d0, wm_mgr_update 0x803ec480) and the
// engine objects it points at; Frame, View, Camera the engine; Sky game logic / file; the parameter nodes the files
// (game logic: the gsys parameter objects); Globals the guest globals read through pointers.
#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace hr::port::env {

/// An engine value of type T at its offset: its bytes, read and written through memcpy (char-typed accesses, as the
/// literal form's byte images). Reads convert to T; a Raw-to-Raw assignment goes through T as well.
template <class T>
struct Raw {
    uint8_t bytes[sizeof(T)] = {};

    operator T() const {
        T v;
        std::memcpy(&v, bytes, sizeof v);
        return v;
    }
    Raw& operator=(T v) {
        std::memcpy(bytes, &v, sizeof v);
        return *this;
    }
    Raw& operator=(const Raw& o) { return *this = static_cast<T>(o); }
    /// The literal form wrote this word as an integer (a constant's bit pattern, see bits_of, or a word copied as it
    /// is): the integer store keeps its code (a float store of the same bits compiles differently)
    template <class U>
    void set_bits(U b) {
        static_assert(sizeof(U) == sizeof(T));
        std::memcpy(bytes, &b, sizeof b);
    }
    void copy_bits(const Raw& o) {
        std::conditional_t<sizeof(T) == 8, uint64_t, uint32_t> b;
        std::memcpy(&b, o.bytes, sizeof b);
        std::memcpy(bytes, &b, sizeof b);
    }
    Raw() = default;
    Raw(const Raw&) = default;
};

/// A float constant's bit pattern, at compile time (for Raw::set_bits)
consteval uint32_t bits_of(float v) { return std::bit_cast<uint32_t>(v); }

/// A byte the code compares with 1 (cmp w, #1): a bool stored as a byte
constexpr uint8_t kByteTrue = 1;

/// The byte of a flags word that holds a mask's bits, masked: the code tests these with a byte load (ldrb of the
/// byte at the word's offset + n), and so does this
template <class T>
constexpr int mask_byte_index(T mask) {
    return std::countr_zero(mask) / 8;
}
template <class T>
uint8_t masked_byte(const Raw<T>& word, T mask) {
    return word.bytes[mask_byte_index(mask)] & (uint8_t)(mask >> 8 * mask_byte_index(mask));
}

// ==== flags and states ===============================================================================================

/// Scene::stage_mode and StageParam::mode (meaning unknown: named by what the handle section does with them)
enum class StageMode : uint32_t {
    kMode1 = 1,       // C10Object::mode_not_1 = 0
    kMode2 = 2,       // C10Object::mode_is_2 = 1
    kMode3 = 3,       // C10Object::mode_not_3 = 0
    kFromParam = 4,   // the scene's mode: take StageParam::mode (or kMode3 when the flag table / E898 bit says so)
};

/// Scene::render_flags (+0xe20; lod/instance_lod.h has bit 22). Meaning unknown; named by their effect here
namespace SceneRenderFlag {
constexpr uint64_t kSkipD60Update = 1ull << 13;     // byte +0xe21 bit 5: f_80494020 is not called
constexpr uint64_t kC10Unk2c = 1ull << 23;          // C10Object::unk_2c when SceneEnvFlag::kC10FromEnv is clear
constexpr uint64_t kFrameFlagUnk0 = 1ull << 26;     // byte +0xe23 bit 2: FrameFlag::kUnk0 (with the view state)
constexpr uint64_t kItem21c = 1ull << 40;           // Item::unk_21c = 1 (env 0x40c)
constexpr uint64_t kItem218 = 1ull << 41;           // Item::unk_218 = 1 (env 0x408)
}  // namespace SceneRenderFlag

/// Scene::lod_flags (+0xe30; lod/instance_lod.h has bit 3). Meaning unknown
namespace SceneLodFlag {
constexpr uint32_t kLocalShadowA = 1u << 0;   // with kLocalShadowB: Item::local_shadow[4..5] = 0, 0.001 unless kKeep
constexpr uint32_t kLocalShadowB = 1u << 1;
constexpr uint32_t kLocalShadowKeep = 1u << 2;
}  // namespace SceneLodFlag

/// Scene::env_flags (+0xe34). Meaning unknown; named by their effect here
namespace SceneEnvFlag {
constexpr uint32_t kC10FromEnv = 1u << 5;     // C10Object::unk_2c = bit kC10Value (else SceneRenderFlag::kC10Unk2c)
constexpr int kC10ValueBit = 6;
constexpr uint32_t kOverrideD78 = 1u << 9;    // Item::unk_3e0 / unk_3e4 = kD78On / kD7cOn ? 1 : 0
constexpr uint32_t kD78On = 1u << 10;
constexpr uint32_t kD7cOn = 1u << 11;
constexpr uint32_t kClearItem80 = 1u << 12;   // byte +0xe35 bit 4: Item::unk_80 = 0
constexpr uint32_t kNoStaticShadow = (1u << 13) | (1u << 14);   // byte +0xe35 & 0x60: the static shadow is off
constexpr uint32_t kSkyFog628Off = 1u << 17;  // Item::unk_628 = 0
}  // namespace SceneEnvFlag

/// Scene::flags_1178 (meaning unknown)
namespace SceneFlag1178 {
constexpr uint8_t kUnk14f0 = 1u << 5;   // Scene::unk_14f0 = 1 (when unk_11a3 / unk_11a1 do not decide)
}  // namespace SceneFlag1178

/// Sky::flags (+0xbc0)
namespace SkyFlag {
constexpr uint32_t kCopy = 1u << 2;   // the source is copied into the frame copy ([scene+0xca0])
constexpr uint32_t kFog = 1u << 6;    // with kCopy and the fog settings on: the sky fog words
}  // namespace SkyFlag

/// C10Object::flags (+0x24)
namespace C10Flag {
constexpr uint8_t kKeepOcarinaEvent = 1u << 0;   // ocarina_event is left as it is
}  // namespace C10Flag

/// Fluid::flags (+8)
namespace FluidFlag {
constexpr uint32_t kOcarinaEvent = 1u << 13;   // the "Dm_SY_Ocarina" event runs (phase 1)
}  // namespace FluidFlag

/// SunViewRecord::flags (+0xe)
namespace SunViewFlag {
constexpr uint8_t kUnk1 = 1u << 1;   // frame A58Object::unk_148 is kByteTrue
}  // namespace SunViewFlag

/// CasterRecord::flags (+0x8a, meaning unknown): kUnk1 with kUnk0 or kUnk5 takes the caster from +0x1f0
namespace CasterRecordFlag {
constexpr uint16_t kUnk0 = 1u << 0;
constexpr uint16_t kUnk1 = 1u << 1;
constexpr uint16_t kUnk5 = 1u << 5;
}  // namespace CasterRecordFlag

/// A70Object::flags (+0x278)
namespace A70Flag {
constexpr int kCa8Bit = 12;   // the Ca8Object's flags bit 0
}  // namespace A70Flag

/// Frame::flags (+0x2ee2; meaning unknown, from the view state)
namespace FrameFlag {
constexpr uint8_t kUnk0 = 1u << 0;
constexpr uint8_t kUnk1 = 1u << 1;
}  // namespace FrameFlag

/// FrameViewRecord::flags (+4; meaning unknown)
namespace FrameViewFlag {
constexpr uint32_t kSetByPhase2 = (1u << 1) | (1u << 2) | (1u << 4);
constexpr uint32_t kClearedByPhase2 = 1u << 9;
}  // namespace FrameViewFlag

/// View::setup_flags (+0x5d0; meaning unknown)
namespace ViewSetupFlag {
constexpr uint32_t kClearedByPhase1 = 1u << 4;
constexpr uint32_t kSetByPhase1 = (1u << 7) | (1u << 8);
}  // namespace ViewSetupFlag

/// ViewState::flags_a / flags_b (meaning unknown): a gate bit enables reading a value bit
namespace ViewStateFlag {
constexpr uint32_t kGateA0 = 1u << 8;    // flags_a: read bit kValue0
constexpr uint32_t kGateA1 = 1u << 3;    // flags_a: read bit kValue1
constexpr uint32_t kGateB0 = 1u << 10;   // flags_b: read bit kValue0
constexpr uint32_t kGateB1 = 1u << 0;    // flags_b: read bit kValue1
constexpr int kValue0Bit = 22;           // FrameFlag::kUnk0
constexpr int kValue1Bit = 23;           // FrameFlag::kUnk1
}  // namespace ViewStateFlag

/// E898Object::flags (+0x4d2)
namespace E898Flag {
constexpr int kStageMode3Bit = 3;   // set: the scene's StageMode::kFromParam becomes kMode3
}  // namespace E898Flag

// ==== the parameter nodes ============================================================================================

struct ParamNode;
struct ParamObject;  // opaque: the object a link's control block points at (cast by its vfunc 0)

/// The parameter types the walks cast to (the type statics the vfunc 0 cast takes). kEnvParam: g_84ca99b8 /
/// g_84ca99e0 / g_84ca99f0 (each g_84c9dbd8 + 0x10 under its guard; one type, three statics, C: 0x80497634,
/// 0x831c89e4, 0x804994a8): P, its entries, the ModelLodParam. kStageParam: g_84c9e838 (= g_84c9e848 + 0x10, C:
/// 0x80495ca0): the handle's nodes. kShadowCaster: g_84c9fea0 (= g_84c9feb0 + 0x10, C: 0x80495be8).
enum class ParamType : uint8_t { kEnvParam, kStageParam, kShadowCaster };

/// The integration (virtual: the object's vfunc 0, called as (object, &type static)): the object as a node of that
/// type, or null. The guard's first-time init (__cxa_guard_acquire / release) has no effect on the result.
const ParamNode* cast_param_object(const ParamObject* object, ParamType type);

/// A link's control block (node+0x18 points at it)
struct ParamLink {
    const ParamObject* parent = nullptr;   // +0x00: the parent object; null: dead
    uint32_t generation = 0;               // +0x0c: the parent's generation
};

/// A group of nodes in a list (the embedded list head at node+0x48 / +0x200, and each next group)
struct ParamGroup {
    uint32_t count = 0;                   // +0x08: the node count
    ParamNode* const* nodes = nullptr;    // +0x10
    const ParamGroup* next = nullptr;     // +0x18: the next group
};

/// The own bytes (bit 0: the field is set in this node, else the walk goes to the parent): their node offsets, as
/// the walk takes them. WaterFogEntry:
namespace WaterFogOwn {
constexpr uint32_t kType = 0x90;
constexpr uint32_t kMulColor = 0x91;
constexpr uint32_t kColor = 0x92;
constexpr uint32_t kUnk6c = 0x93;
constexpr uint32_t kUnk4c = 0x94;
constexpr uint32_t kUnk80 = 0x95;
constexpr uint32_t kUnk88 = 0x96;
constexpr uint32_t kUnk84 = 0x97;
constexpr uint32_t kUnk5c = 0x98;
constexpr uint32_t kUnk64 = 0x99;
constexpr uint32_t kUnk60 = 0x9a;
constexpr uint32_t kFarDensity = 0x9b;
constexpr uint32_t kUnk38 = 0x9c;
}  // namespace WaterFogOwn

/// EnvParam (the getter of each in the comment; f_<addr> unlabeled)
namespace EnvParamOwn {
constexpr uint32_t kUnk134 = 0x1b0;                         // f_80494300
constexpr uint32_t kCausticsColor = 0x1b3;                  // f_80499790
constexpr uint32_t kCausticsUvScale = 0x1b6;                // f_804997f0
constexpr uint32_t kCausticsReflectionUvScale = 0x1b7;      // f_80499850
constexpr uint32_t kCausticsFrameCycle = 0x1b8;             // f_8049a730
constexpr uint32_t kCausticsDir = 0x1b9;                    // f_8049aed0
constexpr uint32_t kCausticsReflectionFrameCycle = 0x1ba;   // f_8049af90
constexpr uint32_t kCausticsReflectionDir = 0x1bb;          // f_8049af30
constexpr uint32_t kEntries = 0x1bc;                        // scene_env_param_node_list 0x80499730 (+0x48)
constexpr uint32_t kUnk180 = 0x1d2;                         // f_804998b0
constexpr uint32_t kWaterFog = 0x1d6;                       // the water fog node (+0x38)
constexpr uint32_t kStaticShadowEndDist = 0x1db;            // gfx_msep_static_shadow_end_dist 0x80499af0
constexpr uint32_t kBakeShadowStartDist = 0x1dc;            // gfx_msep_bake_shadow_start_dist 0x80499b50
constexpr uint32_t kUnk168 = 0x1e6;                         // f_804942a0
constexpr uint32_t kUnk164 = 0x1e7;                         // f_80499bb0
constexpr uint32_t kUnk16c = 0x1e8;                         // f_80494240
constexpr uint32_t kUnk160 = 0x1e9;                         // f_80499c10
constexpr uint32_t kShadowOffsetViewzScale = 0x1ea;         // gfx_msep_shadow_offset_viewz_scale 0x80499910
constexpr uint32_t kUnk170 = 0x1eb;
constexpr uint32_t kUnk128 = 0x1ec;                         // f_80499970
constexpr uint32_t kUnk124 = 0x1ed;                         // f_804999d0
constexpr uint32_t kUnk12c = 0x1ee;                         // f_80499a30
constexpr uint32_t kUnk120 = 0x1ef;                         // f_80499a90
constexpr uint32_t kUnkF0 = 0x1f0;
constexpr uint32_t kRainFallIntensity = 0x1f1;
}  // namespace EnvParamOwn

/// StageParam
namespace StageOwn {
constexpr uint32_t kChildren = 0x3aa;    // scene_env_param_handle_list 0x804946a0 (+0x200)
constexpr uint32_t kUnk346 = 0x3ab;
constexpr uint32_t kHeightMap = 0x3c5;   // the height map parameter (+0x168)
constexpr uint32_t kMode = 0x3cc;
}  // namespace StageOwn

/// ModelLodParam
namespace ModelLodOwn {
constexpr uint32_t kStaticOffset = 0x5a;
}  // namespace ModelLodOwn

/// A WaterFogParam entry (the nodes of the env parameter's +0x48 list and its water fog node F). Only the fields the
/// update reads; each has an own byte (WaterFogOwn) that the walk tests.
struct WaterFogEntry {
    uint8_t unk_0[0x38] = {};
    Raw<float> unk_38;         // +0x38: own byte WaterFogOwn::kUnk38 (moved toward by item unk_174)
    Raw<float> color[4];       // +0x3c: Color: rgb and the exponent a (10^(8a - 7)); own byte kColor
    Raw<float> unk_4c[4];      // +0x4c: a colour and its exponent (fog record unk_0c); own byte kUnk4c
    Raw<float> unk_5c;         // +0x5c: own byte kUnk5c
    Raw<float> unk_60;         // +0x60: own byte kUnk60
    Raw<float> unk_64;         // +0x64: own byte kUnk64
    Raw<float> far_density;    // +0x68: FarDensity (I); own byte kFarDensity
    Raw<float> unk_6c;         // +0x6c: own byte kUnk6c
    Raw<float> mul_color[4];   // +0x70: MulColor: rgb and the exponent a; own byte kMulColor
    Raw<float> unk_80;         // +0x80: own byte kUnk80
    Raw<float> unk_84;         // +0x84: own byte kUnk84
    Raw<float> unk_88;         // +0x88: own byte kUnk88
    Raw<int32_t> type;         // +0x8c: WaterFogType: the slot / record index; own byte kType
};
static_assert(offsetof(WaterFogEntry, unk_38) == 0x38);
static_assert(offsetof(WaterFogEntry, color) == 0x3c);
static_assert(offsetof(WaterFogEntry, unk_4c) == 0x4c);
static_assert(offsetof(WaterFogEntry, unk_5c) == 0x5c);
static_assert(offsetof(WaterFogEntry, unk_60) == 0x60);
static_assert(offsetof(WaterFogEntry, unk_64) == 0x64);
static_assert(offsetof(WaterFogEntry, far_density) == 0x68);
static_assert(offsetof(WaterFogEntry, unk_6c) == 0x6c);
static_assert(offsetof(WaterFogEntry, mul_color) == 0x70);
static_assert(offsetof(WaterFogEntry, unk_80) == 0x80);
static_assert(offsetof(WaterFogEntry, unk_84) == 0x84);
static_assert(offsetof(WaterFogEntry, unk_88) == 0x88);
static_assert(offsetof(WaterFogEntry, type) == 0x8c);

/// P, the scene's env parameter (ModelSceneEnvParam, [[scene+0xd28]+0x150]): the fields the update reads. The own
/// bytes are EnvParamOwn; the water fog node (+0x38) and the entry list (+0x48) are ParamNode's host members.
struct EnvParam {
    uint8_t unk_0[0xa0] = {};
    Raw<float> bake_shadow_start_dist;           // +0xa0: BakeShadowStartDist; own byte EnvParamOwn::kBakeShadowStartDist
    Raw<float> caustics_color[4];                // +0xa4: CausticsColor; kCausticsColor
    uint8_t unk_b4[0x8] = {};
    Raw<float> caustics_dir[3];                  // +0xbc: CausticsDir; kCausticsDir
    Raw<float> caustics_frame_cycle;             // +0xc8: CausticsFrameCycle; kCausticsFrameCycle
    Raw<float> caustics_reflection_dir[3];       // +0xcc: CausticsReflectionDir; kCausticsReflectionDir
    Raw<float> caustics_reflection_frame_cycle;  // +0xd8: CausticsReflectionFrameCycle; kCausticsReflectionFrameCycle
    Raw<float> caustics_reflection_uv_scale;     // +0xdc: CausticsReflectionUVScale; kCausticsReflectionUvScale
    Raw<float> caustics_uv_scale;                // +0xe0: CausticsUVScale; kCausticsUvScale
    uint8_t unk_e4[0xc] = {};
    Raw<float> unk_f0;                           // +0xf0: kUnkF0
    uint8_t unk_f4[0x2c] = {};
    Raw<float> unk_120;                          // +0x120: kUnk120
    Raw<float> unk_124;                          // +0x124: kUnk124
    Raw<float> unk_128;                          // +0x128: kUnk128
    Raw<float> unk_12c;                          // +0x12c: kUnk12c
    uint8_t unk_130[0x4] = {};
    Raw<float> unk_134;                          // +0x134: kUnk134 (the getter f_80494300)
    uint8_t unk_138[0x24] = {};
    Raw<float> rain_fall_intensity;              // +0x15c: RainFallIntensity; kRainFallIntensity
    Raw<float> unk_160;                          // +0x160: kUnk160
    Raw<float> unk_164;                          // +0x164: kUnk164
    Raw<float> unk_168;                          // +0x168: kUnk168
    Raw<float> unk_16c;                          // +0x16c: kUnk16c
    Raw<float> unk_170;                          // +0x170: kUnk170
    Raw<float> shadow_offset_viewz_scale;        // +0x174: kShadowOffsetViewzScale (gfx_msep_shadow_offset_viewz_scale)
    uint8_t unk_178[0x8] = {};
    Raw<float> unk_180;                          // +0x180: kUnk180
    uint8_t unk_184[0x18] = {};
    Raw<float> static_shadow_end_dist;           // +0x19c: StaticDepthShadowEndDist; kStaticShadowEndDist
};
static_assert(offsetof(EnvParam, bake_shadow_start_dist) == 0xa0);
static_assert(offsetof(EnvParam, caustics_color) == 0xa4);
static_assert(offsetof(EnvParam, caustics_dir) == 0xbc);
static_assert(offsetof(EnvParam, caustics_frame_cycle) == 0xc8);
static_assert(offsetof(EnvParam, caustics_reflection_dir) == 0xcc);
static_assert(offsetof(EnvParam, caustics_reflection_frame_cycle) == 0xd8);
static_assert(offsetof(EnvParam, caustics_reflection_uv_scale) == 0xdc);
static_assert(offsetof(EnvParam, caustics_uv_scale) == 0xe0);
static_assert(offsetof(EnvParam, unk_f0) == 0xf0);
static_assert(offsetof(EnvParam, unk_120) == 0x120);
static_assert(offsetof(EnvParam, unk_124) == 0x124);
static_assert(offsetof(EnvParam, unk_128) == 0x128);
static_assert(offsetof(EnvParam, unk_12c) == 0x12c);
static_assert(offsetof(EnvParam, unk_134) == 0x134);
static_assert(offsetof(EnvParam, rain_fall_intensity) == 0x15c);
static_assert(offsetof(EnvParam, unk_160) == 0x160);
static_assert(offsetof(EnvParam, unk_164) == 0x164);
static_assert(offsetof(EnvParam, unk_168) == 0x168);
static_assert(offsetof(EnvParam, unk_16c) == 0x16c);
static_assert(offsetof(EnvParam, unk_170) == 0x170);
static_assert(offsetof(EnvParam, shadow_offset_viewz_scale) == 0x174);
static_assert(offsetof(EnvParam, unk_180) == 0x180);
static_assert(offsetof(EnvParam, static_shadow_end_dist) == 0x19c);

/// A stage parameter node (the handle's nodes, type ParamType::kStage): the fields the update reads. The height map
/// parameter (+0x168) and the child list (+0x200) are ParamNode's host members.
struct StageParam {
    uint8_t unk_0[0x334] = {};
    Raw<StageMode> mode;        // +0x334: the mode the scene's StageMode::kFromParam takes; own byte StageOwn::kMode
    uint8_t unk_338[0xe] = {};
    Raw<uint8_t> unk_346;       // +0x346: non-zero: item unk_3c = 1; own byte StageOwn::kUnk346
    uint8_t unk_347[0x1] = {};
};
static_assert(offsetof(StageParam, mode) == 0x334);
static_assert(offsetof(StageParam, unk_346) == 0x346);

/// The scene's ModelLodParam ([[scene+0xd50]+0x150], as param/param_node.h has it): the field phase 1 reads.
struct ModelLodParam {
    uint8_t unk_0[0x54] = {};
    Raw<float> static_offset;  // +0x54: StaticOffset; own byte ModelLodOwn::kStaticOffset
};
static_assert(offsetof(ModelLodParam, static_offset) == 0x54);

/// A parameter node: the engine part viewed as the node's class (the walk tests its own bytes by offset), the
/// pointers and the embedded groups as host members.
struct alignas(16) ParamNode {
    union {
        uint8_t bytes[0x400] = {};      // the engine part
        WaterFogEntry water_fog_entry;  // a WaterFogParam entry (and the water fog node)
        EnvParam env;                   // P
        StageParam stage;               // a stage node
        ModelLodParam lod;              // the ModelLodParam
    };
    uint64_t has_parent = 0;                  // +0x10: non-zero: has a parent link
    const ParamLink* parent_link = nullptr;   // +0x18: the link's control block
    uint32_t parent_generation = 0;           // +0x20: the link's generation
    const ParamNode* water_fog = nullptr;     // +0x38: P's water fog node F (C: 0x80495f24)
    ParamGroup entries;                       // +0x48: P's entry list head (scene_env_param_node_list)
    const void* height_map_param = nullptr;   // +0x168: a stage's HeightMapParam (C: 0x80495d14)
    ParamGroup children;                      // +0x200: a stage's list head (scene_env_param_handle_list)
};

// ==== the handle, its release queue, the flag table ==================================================================

/// The handle object [[g_84c9e8a0]+0x38] (H; game logic: a referenced parameter resource)
struct ParamHandle {
    const ParamObject* object = nullptr;   // +0x150 as the object vfunc 0 casts (C: 0x80495448)
    const ParamNode* node = nullptr;       // +0x150 as a node (the walks start here)
    uint32_t ref_count = 0;                // +0x164 (ldadd / cas)
    char* name = nullptr;                  // +0x38: the name buffer
    int32_t name_size = 0;                 // +0x40: the buffer size (the name is cut at name[name_size - 1])
};

/// The release queue *[g_84ca0448] (Q): a ring of 64-bit name hashes
struct ReleaseQueue {
    const void* filter = nullptr;   // +0x18: the filter object (vfunc +0x20 says whether H's release is queued)
    int32_t capacity = 0;           // +0x60: a power of two (the slot is head & (capacity - 1))
    uint64_t* ring = nullptr;       // +0x68
    int32_t head = 0;               // +0x70 (written by CAS)
    int32_t tail = 0;               // +0x74
};

/// A flag table object (0x40 bytes in the guest; vtable at +0)
struct FlagObject {
    const void* vtable = nullptr;      // +0x00 (vfunc +0x20: the ready count, flag_object_ready_count)
    const uint32_t* value = nullptr;   // +0x28: the value word
};

/// A flag table value (0x18 bytes)
struct FlagValue {
    uint8_t unk_00[0x16] = {};
    uint8_t value = 0;                 // +0x16
    uint8_t unk_17 = 0;
};

/// The named-flag table *[g_84c9e180] (T; game logic): two open-addressing tables keyed by 32-bit hash
struct FlagTable {
    const FlagValue* values = nullptr;        // +0x18: table 1 values
    uint32_t value_count = 0;                 // +0x10
    const uint32_t* slots = nullptr;          // +0x20: table 1 slots, {key, value index} pairs
    uint32_t slot_count = 0;                  // +0x2c
    const FlagObject* objects = nullptr;      // +0x78: table 2 objects (index i: the guest's +0x78 + i * 0x40)
    uint32_t object_count = 0;                // +0x70
    const uint32_t* object_slots = nullptr;   // +0x80: table 2 slots
    uint32_t object_slot_count = 0;           // +0x8c
};

// ==== the scene's objects =========================================================================================

/// A record of [[scene+0xb28]+0x18] (0x7408 bytes; consecutive here at the host stride): one per view.
struct alignas(16) CascadeRecord {
    uint8_t unk_0[0x7358] = {};
    Raw<float> unk_7358;          // +0x7358: the split distance numerator of phase 1
    uint8_t unk_735c[0x8] = {};
    Raw<float> unk_7364;          // +0x7364: phase 1's s8 when no caster replaces it
    uint8_t unk_7368[0xa0] = {};
};
static_assert(offsetof(CascadeRecord, unk_7358) == 0x7358);
static_assert(offsetof(CascadeRecord, unk_7364) == 0x7364);

/// [scene+0xb30]: the sun (engine). Its per-view records are Scene::sun_views.
struct alignas(16) Sun {
    uint8_t unk_0[0x10] = {};
    Raw<uint32_t> view_count;       // +0x10: the count of view_records
    uint8_t unk_14[0x78] = {};
    Raw<float> light_direction[3];  // +0x8c: the light state's unk_198 (I: the sun direction)
    uint8_t unk_98[0x18] = {};
    Raw<float> unk_b0;              // +0xb0
    Raw<float> unk_b4;              // +0xb4
    uint8_t unk_b8[0x48] = {};
};
static_assert(offsetof(Sun, view_count) == 0x10);
static_assert(offsetof(Sun, light_direction) == 0x8c);
static_assert(offsetof(Sun, unk_b0) == 0xb0);
static_assert(offsetof(Sun, unk_b4) == 0xb4);

/// A per-view record of the sun ([[scene+0xb30]+0x18], 0x10 bytes).
struct alignas(16) SunViewRecord {
    Raw<float> unk_00;        // +0x0: the b78 record's value
    uint8_t unk_4[0x4] = {};
    Raw<float> unk_08;        // +0x8: set to 1
    uint8_t unk_c[0x2] = {};
    Raw<uint8_t> flags;       // +0xe: SunViewFlag
    uint8_t unk_f[0x1] = {};
};
static_assert(offsetof(SunViewRecord, unk_00) == 0x0);
static_assert(offsetof(SunViewRecord, unk_08) == 0x8);
static_assert(offsetof(SunViewRecord, flags) == 0xe);

/// [scene+0xb68]: the fluid object (engine, fluid_update 0x8048b8a0; docs/graphics/fluid.md).
struct alignas(16) Fluid {
    uint8_t unk_0[0x8] = {};
    Raw<uint32_t> flags;             // +0x8: FluidFlag
    uint8_t unk_c[0x2854] = {};
    Raw<float> grid_words[8];        // +0x2860: the grid words fluid_update writes (C: 0x8048cb08..; item fluid_grid)
    uint8_t unk_2880[0x15] = {};
    Raw<uint16_t> height_map_layer;  // +0x2895: scene_env_height_map_params' fifth argument (I: the layer)
    uint8_t unk_2897[0x69] = {};
};
static_assert(offsetof(Fluid, flags) == 0x8);
static_assert(offsetof(Fluid, grid_words) == 0x2860);
static_assert(offsetof(Fluid, height_map_layer) == 0x2895);

/// A record of [[scene+0xb78]+0x10] (0x28 bytes in the guest, 0x30 at the host stride).
struct alignas(16) B78Record {
    Raw<float> unk_00;         // +0x0: copied into the sun view record
    uint8_t unk_4[0x24] = {};
};
static_assert(offsetof(B78Record, unk_00) == 0x0);

/// [scene+0xb90] (U).
struct alignas(16) B90Object {
    uint8_t unk_0[0x18] = {};
    Raw<float> unk_18;         // +0x18: item unk_90 = unk_18 * unk_28
    uint8_t unk_1c[0xc] = {};
    Raw<float> unk_28;         // +0x28
    uint8_t unk_2c[0x4] = {};
};
static_assert(offsetof(B90Object, unk_18) == 0x18);
static_assert(offsetof(B90Object, unk_28) == 0x28);

/// [scene+0xba8]: the LocalDepthShadow object (engine; docs/graphics/blocks-environment.md env 0x3f0..0x404).
struct alignas(16) LocalDepthShadow {
    uint8_t unk_0[0xb88] = {};
    Raw<float> unk_b88;            // +0xb88: local_depth_shadow_ctor: 1.5
    uint8_t unk_b8c[0x18] = {};
    Raw<float> unk_ba4;            // +0xba4: ctor: 0
    Raw<float> unk_ba8;            // +0xba8: ctor: 0.5
    uint8_t unk_bac[0x74] = {};
    Raw<float> static_shadow_end;  // +0xc20: written by the update (item static_shadow_end)
    Raw<float> unk_c24;            // +0xc24: ctor: 5
    uint8_t unk_c28[0x8] = {};
};
static_assert(offsetof(LocalDepthShadow, unk_b88) == 0xb88);
static_assert(offsetof(LocalDepthShadow, unk_ba4) == 0xba4);
static_assert(offsetof(LocalDepthShadow, unk_ba8) == 0xba8);
static_assert(offsetof(LocalDepthShadow, static_shadow_end) == 0xc20);
static_assert(offsetof(LocalDepthShadow, unk_c24) == 0xc24);

/// [scene+0xc00] (U).
struct alignas(16) C00Object {
    uint8_t unk_0[0x310] = {};
    Raw<float> unk_310;         // +0x310: min(light state unk_178, 1)
    uint8_t unk_314[0xc] = {};
};
static_assert(offsetof(C00Object, unk_310) == 0x310);

/// [scene+0xc10] (U): phase 4's tail call argument; the handle section and phase 1 write it.
struct alignas(16) C10Object {
    uint8_t unk_0[0x20] = {};
    Raw<uint8_t> mode_not_1;         // +0x20: StageMode != kMode1
    uint8_t unk_21[0x3] = {};
    Raw<uint8_t> flags;              // +0x24: C10Flag
    Raw<uint8_t> mode_is_2;          // +0x25: StageMode == kMode2
    Raw<uint8_t> mode_not_3;         // +0x26: StageMode != kMode3
    Raw<uint8_t> ocarina_event;      // +0x27: 1 while the "Dm_SY_Ocarina" event runs (phase 1)
    uint8_t unk_28[0x4] = {};
    Raw<uint8_t> unk_2c;             // +0x2c: from the scene flags
    uint8_t unk_2d[0x3] = {};
    Raw<float> ocarina_event_value;  // +0x30: the event's value (frame a58 unk_208)
    Raw<float> ocarina_event_range;  // +0x34: 100000 with the event
    uint8_t unk_38[0x8] = {};
};
static_assert(offsetof(C10Object, mode_not_1) == 0x20);
static_assert(offsetof(C10Object, flags) == 0x24);
static_assert(offsetof(C10Object, mode_is_2) == 0x25);
static_assert(offsetof(C10Object, mode_not_3) == 0x26);
static_assert(offsetof(C10Object, ocarina_event) == 0x27);
static_assert(offsetof(C10Object, unk_2c) == 0x2c);
static_assert(offsetof(C10Object, ocarina_event_value) == 0x30);
static_assert(offsetof(C10Object, ocarina_event_range) == 0x34);

/// [scene+0xc50]: the volume fog (engine, volume_fog_update 0x80491580).
struct alignas(16) VolumeFog {
    uint8_t unk_0[0xe30] = {};
    uint8_t fog_sets[0x244] = {};  // +0xe30: the five fog records (FogRecord, 0x74 bytes each)
    uint8_t unk_1074[0xf4] = {};
    Raw<float> unk_1168;           // +0x1168
    Raw<float> unk_116c;           // +0x116c
    Raw<float> unk_1170;           // +0x1170
    uint8_t unk_1174[0x34] = {};
    Raw<float> unk_11a8;           // +0x11a8
    uint8_t unk_11ac[0xac] = {};
    Raw<float> unk_1258;           // +0x1258
    Raw<float> unk_125c;           // +0x125c
    uint8_t unk_1260[0x14] = {};
    Raw<uint8_t> clear_item_49c;   // +0x1274: 1: item unk_49c = 0
    Raw<uint8_t> clear_item_478;   // +0x1275: 1: item sky_fog_copy[10] = 0
    Raw<uint8_t> unk_1276;         // +0x1276: frame b28 unk_2b0 = this ^ 1
    uint8_t unk_1277[0x89] = {};
};
static_assert(offsetof(VolumeFog, fog_sets) == 0xe30);
static_assert(offsetof(VolumeFog, unk_1168) == 0x1168);
static_assert(offsetof(VolumeFog, unk_116c) == 0x116c);
static_assert(offsetof(VolumeFog, unk_1170) == 0x1170);
static_assert(offsetof(VolumeFog, unk_11a8) == 0x11a8);
static_assert(offsetof(VolumeFog, unk_1258) == 0x1258);
static_assert(offsetof(VolumeFog, unk_125c) == 0x125c);
static_assert(offsetof(VolumeFog, clear_item_49c) == 0x1274);
static_assert(offsetof(VolumeFog, clear_item_478) == 0x1275);
static_assert(offsetof(VolumeFog, unk_1276) == 0x1276);

/// [[scene+0xc50]+0x1250] (the volume fog's SceneContext copy).
struct alignas(16) VolumeFogContext {
    uint8_t unk_0[0x1d0] = {};
    alignas(16) Raw<float> height_map_param0[4];  // +0x1d0: scene_env_height_map_params_b's first output
    alignas(16) Raw<float> height_map_param1[4];  // +0x1e0: its second output
    uint8_t unk_1f0[0x10] = {};
};
static_assert(offsetof(VolumeFogContext, height_map_param0) == 0x1d0);
static_assert(offsetof(VolumeFogContext, height_map_param1) == 0x1e0);

/// [scene+0xc58]: the water surface (engine, water_surface_sim_update 0x8048d9a0).
struct alignas(16) WaterSurface {
    uint8_t unk_0[0x1c0] = {};
    Raw<float> words[4];        // +0x1c0: item water_surface
};
static_assert(offsetof(WaterSurface, words) == 0x1c0);

/// [scene+0xc60] (U).
struct alignas(16) C60Object {
    uint8_t unk_0[0x29c] = {};
    Raw<float> unk_29c;         // +0x29c: item unk_300 (env 0x4f0)
};
static_assert(offsetof(C60Object, unk_29c) == 0x29c);

/// [sky+0x528]: the sky fog settings.
struct SkyFogSettings {
    Raw<uint8_t> enabled_a;     // +0x0: 1: on (with enabled_b)
    uint8_t unk_1[0x1] = {};
    Raw<uint8_t> enabled_b;     // +0x2
    uint8_t unk_3[0xb71] = {};
    Raw<float> unk_b74;         // +0xb74: item sky_fog unk_61c
};
static_assert(offsetof(SkyFogSettings, enabled_a) == 0x0);
static_assert(offsetof(SkyFogSettings, enabled_b) == 0x2);
static_assert(offsetof(SkyFogSettings, unk_b74) == 0xb74);

/// The sky state: [scene+0xc98] the source (game logic / file), [scene+0xca0] the per-frame copy the update makes.
struct alignas(16) Sky {
    uint8_t unk_0[0x678] = {};
    Raw<float> unk_678;           // +0x678: clamped to >= 0 in the copy
    uint8_t unk_67c[0x1c] = {};
    Raw<float> unk_698;           // +0x698: clamped to [0, 1]
    uint8_t unk_69c[0x1c] = {};
    Raw<float> unk_6b8;           // +0x6b8: clamped to >= 0
    uint8_t unk_6bc[0x4] = {};
    Raw<float> sun_direction[3];  // +0x6c0: normalised in the copy
    uint8_t unk_6cc[0x24] = {};
    Raw<float> unk_6f0[3];        // +0x6f0: scaled by unk_718 in the copy
    Raw<float> unk_6fc;           // +0x6fc: the copy: 1 (the source value moves to unk_718)
    uint8_t unk_700[0x18] = {};
    Raw<float> unk_718;           // +0x718
    uint8_t unk_71c[0x44] = {};
    uint8_t unk_760[0x100] = {};  // +0x760: seven 16-byte words at +0x760 + k * 0x28 (copied)
    Raw<float> unk_860;           // +0x860
    uint8_t unk_864[0x1c] = {};
    Raw<float> fog_start;         // +0x880: I: item sky_fog_scale = 1 / (fog_end - fog_start)
    uint8_t unk_884[0x1c] = {};
    Raw<float> fog_end;           // +0x8a0
    uint8_t unk_8a4[0x1c] = {};
    Raw<float> unk_8c0;           // +0x8c0
    uint8_t unk_8c4[0x1c] = {};
    Raw<float> unk_8e0;           // +0x8e0
    uint8_t unk_8e4[0x1c] = {};
    Raw<float> unk_900;           // +0x900
    uint8_t unk_904[0x1c] = {};
    Raw<float> unk_920;           // +0x920
    uint8_t unk_924[0x1c] = {};
    Raw<float> unk_940;           // +0x940
    uint8_t unk_944[0x1c] = {};
    Raw<float> unk_960;           // +0x960
    uint8_t unk_964[0x1c] = {};
    Raw<float> unk_980;           // +0x980
    uint8_t unk_984[0x1c] = {};
    Raw<float> unk_9a0;           // +0x9a0
    uint8_t unk_9a4[0x1c] = {};
    Raw<float> unk_9c0[4];        // +0x9c0
    uint8_t unk_9d0[0xe0] = {};
    Raw<float> unk_ab0;           // +0xab0
    uint8_t unk_ab4[0x1c] = {};
    Raw<float> unk_ad0;           // +0xad0
    uint8_t unk_ad4[0x1c] = {};
    Raw<float> unk_af0;           // +0xaf0
    uint8_t unk_af4[0xcc] = {};
    Raw<uint32_t> flags;          // +0xbc0: SkyFlag
    uint8_t unk_bc4[0x3c] = {};
    const SkyFogSettings* fog_settings = nullptr;   // +0x528
};
static_assert(offsetof(Sky, unk_678) == 0x678);
static_assert(offsetof(Sky, unk_698) == 0x698);
static_assert(offsetof(Sky, unk_6b8) == 0x6b8);
static_assert(offsetof(Sky, sun_direction) == 0x6c0);
static_assert(offsetof(Sky, unk_6f0) == 0x6f0);
static_assert(offsetof(Sky, unk_6fc) == 0x6fc);
static_assert(offsetof(Sky, unk_718) == 0x718);
static_assert(offsetof(Sky, unk_760) == 0x760);
static_assert(offsetof(Sky, unk_860) == 0x860);
static_assert(offsetof(Sky, fog_start) == 0x880);
static_assert(offsetof(Sky, fog_end) == 0x8a0);
static_assert(offsetof(Sky, unk_8c0) == 0x8c0);
static_assert(offsetof(Sky, unk_8e0) == 0x8e0);
static_assert(offsetof(Sky, unk_900) == 0x900);
static_assert(offsetof(Sky, unk_920) == 0x920);
static_assert(offsetof(Sky, unk_940) == 0x940);
static_assert(offsetof(Sky, unk_960) == 0x960);
static_assert(offsetof(Sky, unk_980) == 0x980);
static_assert(offsetof(Sky, unk_9a0) == 0x9a0);
static_assert(offsetof(Sky, unk_9c0) == 0x9c0);
static_assert(offsetof(Sky, unk_ab0) == 0xab0);
static_assert(offsetof(Sky, unk_ad0) == 0xad0);
static_assert(offsetof(Sky, unk_af0) == 0xaf0);
static_assert(offsetof(Sky, flags) == 0xbc0);

/// *[scene+0xca8] (U); its records are Scene::ca8_records.
struct alignas(16) Ca8Object {
    uint8_t unk_0[0x1c0] = {};
    Raw<uint32_t> record_count;  // +0x1c0
    uint8_t unk_1c4[0x24] = {};
    Raw<uint8_t> flags;          // +0x1e8: bit 0 goes to frame a70 flags bit 12
    uint8_t unk_1e9[0x7] = {};
};
static_assert(offsetof(Ca8Object, record_count) == 0x1c0);
static_assert(offsetof(Ca8Object, flags) == 0x1e8);

/// A record of [[scene+0xca8]+0x1c8] (0x388 bytes).
struct alignas(16) Ca8Record {
    uint8_t unk_0[0x380] = {};
    Raw<float> unk_380;         // +0x380: frame a70 record unk_128
    uint8_t unk_384[0x4] = {};
};
static_assert(offsetof(Ca8Record, unk_380) == 0x380);

/// [scene+0x9a8]: the light state L (game logic; docs/graphics/blocks-environment.md "the light set").
struct alignas(16) LightState {
    uint8_t unk_0[0x128] = {};
    Raw<float> color[3];         // +0x128: I: the light colour (times intensity)
    uint8_t unk_134[0x44] = {};
    Raw<float> intensity;        // +0x178: I
    uint8_t unk_17c[0x1c] = {};
    Raw<float> unk_198[3];       // +0x198: I: the light direction
    uint8_t unk_1a4[0xc] = {};
};
static_assert(offsetof(LightState, color) == 0x128);
static_assert(offsetof(LightState, intensity) == 0x178);
static_assert(offsetof(LightState, unk_198) == 0x198);

// ==== the frame, the view, the item, the scene =====================================================================

/// A frame shadow record ([frame+0x138], 0x5548 bytes).
struct alignas(16) ShadowRecord {
    uint8_t unk_0[0x4d0] = {};
    Raw<float> split_distances[6];    // +0x4d0: the light list's values minus the margins
    uint8_t unk_4e8[0x120] = {};
    uint8_t cascade_area[0x10] = {};  // +0x608: sun_shadow_split_update / light_local_shadow_update write here
    uint8_t unk_618[0x4f30] = {};
};
static_assert(offsetof(ShadowRecord, split_distances) == 0x4d0);
static_assert(offsetof(ShadowRecord, cascade_area) == 0x608);

/// *[shadow record +0x5f0].
struct alignas(16) CasterRecord {
    uint8_t unk_0[0x8a] = {};
    Raw<uint16_t> flags;       // +0x8a: CasterRecordFlag
    uint8_t unk_8c[0x4] = {};
};
static_assert(offsetof(CasterRecord, flags) == 0x8a);

/// [[shadow record +0x5f8]+0x100]: the light set (0x50 bytes).
struct LightSet {
    Raw<float> direction[3];    // +0x0: the light state's unk_198 (or 0, 0, 1)
    Raw<float> unk_0c;          // +0xc: 0
    uint8_t unk_10[0xc] = {};
    Raw<float> unk_1c;          // +0x1c: 0
    Raw<float> color[3];        // +0x20: colour x intensity (or 1)
    Raw<float> unk_2c;          // +0x2c: 1
    uint8_t unk_30[0x18] = {};
    Raw<float> unk_48;          // +0x48: the sky source's unk_ad0
    Raw<float> unk_4c;          // +0x4c: unk_af0
};
static_assert(offsetof(LightSet, direction) == 0x0);
static_assert(offsetof(LightSet, unk_0c) == 0xc);
static_assert(offsetof(LightSet, unk_1c) == 0x1c);
static_assert(offsetof(LightSet, color) == 0x20);
static_assert(offsetof(LightSet, unk_2c) == 0x2c);
static_assert(offsetof(LightSet, unk_48) == 0x48);
static_assert(offsetof(LightSet, unk_4c) == 0x4c);

/// [frame+0x168]: the light list.
struct alignas(16) LightList {
    uint8_t unk_0[0x1008] = {};
    Raw<float> unk_1008;          // +0x1008
    uint8_t unk_100c[0x1c] = {};
    Raw<float> unk_1028;          // +0x1028
    uint8_t unk_102c[0x1c] = {};
    Raw<float> unk_1048;          // +0x1048
    uint8_t unk_104c[0x1c] = {};
    Raw<float> unk_1068;          // +0x1068
    uint8_t unk_106c[0x1c] = {};
    Raw<float> unk_1088;          // +0x1088
    uint8_t unk_108c[0x1c] = {};
    Raw<float> unk_10a8;          // +0x10a8
    uint8_t unk_10ac[0x54] = {};
};
static_assert(offsetof(LightList, unk_1008) == 0x1008);
static_assert(offsetof(LightList, unk_1028) == 0x1028);
static_assert(offsetof(LightList, unk_1048) == 0x1048);
static_assert(offsetof(LightList, unk_1068) == 0x1068);
static_assert(offsetof(LightList, unk_1088) == 0x1088);
static_assert(offsetof(LightList, unk_10a8) == 0x10a8);

/// A record of [frame+0xd60] (0x15d0 bytes).
struct alignas(16) D60Record {
    uint8_t unk_0[0x398] = {};
    uint8_t unk_398[0x10] = {};    // +0x398: f_80494020's argument
    uint8_t unk_3a8[0x1228] = {};
};
static_assert(offsetof(D60Record, unk_398) == 0x398);

/// [frame+0xcf8].
struct alignas(16) Cf8Object {
    uint8_t unk_0[0x528] = {};
    Raw<float> unk_528;         // +0x528
    uint8_t unk_52c[0x4] = {};
};
static_assert(offsetof(Cf8Object, unk_528) == 0x528);

/// [frame+0x1a58] (game logic).
struct alignas(16) A58Object {
    uint8_t unk_0[0x148] = {};
    Raw<uint8_t> unk_148;          // +0x148: kByteTrue: SunViewFlag::kUnk2
    uint8_t unk_149[0xbf] = {};
    Raw<float> unk_208;            // +0x208: the Ocarina event value
    uint8_t unk_20c[0x5c] = {};
    Raw<float> unk_268;            // +0x268: >= 2: the event is on
    uint8_t unk_26c[0xe74] = {};
    Raw<uint8_t> unk_10e0;         // +0x10e0: kByteTrue: the event is on
    uint8_t unk_10e1[0x11f] = {};
};
static_assert(offsetof(A58Object, unk_148) == 0x148);
static_assert(offsetof(A58Object, unk_208) == 0x208);
static_assert(offsetof(A58Object, unk_268) == 0x268);
static_assert(offsetof(A58Object, unk_10e0) == 0x10e0);

/// [frame+0x1a70]; its records are Frame::a70_records.
struct alignas(16) A70Object {
    uint8_t unk_0[0x1c0] = {};
    Raw<uint32_t> record_count;  // +0x1c0
    uint8_t unk_1c4[0xb4] = {};
    Raw<uint32_t> flags;         // +0x278: A70Flag
    uint8_t unk_27c[0x44] = {};
};
static_assert(offsetof(A70Object, record_count) == 0x1c0);
static_assert(offsetof(A70Object, flags) == 0x278);

/// A record of [[frame+0x1a70]+0x1c8].
struct alignas(16) A70Record {
    uint8_t unk_0[0x128] = {};
    Raw<float> unk_128;          // +0x128
    uint8_t unk_12c[0x14] = {};
};
static_assert(offsetof(A70Record, unk_128) == 0x128);

/// [frame+0x1b28].
struct alignas(16) B28Object {
    uint8_t unk_0[0x2b0] = {};
    Raw<uint8_t> unk_2b0;       // +0x2b0
    uint8_t unk_2b1[0xf] = {};
};
static_assert(offsetof(B28Object, unk_2b0) == 0x2b0);

/// A record of [[frame+0x1b70]+0x10] (0x53d8 bytes).
struct alignas(16) FrameViewRecord {
    uint8_t unk_0[0x4] = {};
    Raw<uint32_t> flags;         // +0x4: FrameViewFlag
    uint8_t unk_8[0x53d0] = {};
};
static_assert(offsetof(FrameViewRecord, flags) == 0x4);

/// A record of [frame+0x3280] (0x830 bytes).
struct alignas(16) Record3280 {
    uint8_t unk_0[0x810] = {};
    Raw<uint8_t> flags;          // +0x810: bit 0 cleared by phase 2
    uint8_t unk_811[0x1f] = {};
};
static_assert(offsetof(Record3280, flags) == 0x810);

/// [frame+0x30f0].
struct alignas(16) F30f0Object {
    uint8_t unk_0[0xb30] = {};
    Raw<uint32_t> count;        // +0xb30: item unk_420 = count - 1
    uint8_t unk_b34[0xc] = {};
};
static_assert(offsetof(F30f0Object, count) == 0xb30);

/// The frame / renderer context (a1[0]). Its record arrays are indexed by the view index, clamped to 0 when out of
/// range.
struct alignas(16) Frame {
    uint8_t unk_0[0x190c] = {};
    Raw<uint8_t> view_setup_flags;  // +0x190c: bits 0 | 1: phase 1 refreshes the view setup
    uint8_t unk_190d[0x15d5] = {};
    Raw<uint8_t> flags;             // +0x2ee2: FrameFlag
    uint8_t unk_2ee3[0xc5d] = {};
    Raw<float> delta_time;          // +0x3b40: I: the frame's step (a rate multiplier)
    uint8_t unk_3b44[0xbc] = {};
    uint32_t shadow_record_count = 0;              // +0x130
    ShadowRecord* shadow_records = nullptr;        // +0x138
    struct ShadowRecordLinks {
        const void* caster_record = nullptr;       // [rec+0x5f0]: C
        CasterRecord* caster_record_mem = nullptr;  // *[rec+0x5f0]
        const void* caster_80 = nullptr;           // [C+0x80]
        const void* caster_1f0 = nullptr;          // [C+0x1f0]
        const void* caster_1f0_160 = nullptr;      // [[C+0x1f0]+0x160]
        const float* light_transform = nullptr;    // [C+0x78]: f+8..+0x34, null: none
        LightSet* light_set = nullptr;             // [[rec+0x5f8]+0x100], null: none
    };
    ShadowRecordLinks* shadow_record_links = nullptr;  // one per shadow record
    LightList* light_list = nullptr;               // +0x168
    uint32_t d60_count = 0;                        // +0xd58
    D60Record* d60_records = nullptr;              // +0xd60
    const float* const* d60_vectors = nullptr;     // [rec+0x378] per record (3 floats)
    const Cf8Object* cf8 = nullptr;                // +0xcf8
    const A58Object* a58 = nullptr;                // +0x1a58
    A70Object* a70 = nullptr;                      // +0x1a70
    const A70Record* a70_records = nullptr;        // [+0x1a70]+0x1c8
    B28Object* b28 = nullptr;                      // +0x1b28
    struct ViewRecords { uint32_t count; FrameViewRecord* records; };  // +8, +0x10
    ViewRecords* view_records = nullptr;           // +0x1b70
    uint32_t record_3280_count = 0;                // +0x3278
    Record3280* records_3280 = nullptr;            // +0x3280
    const F30f0Object* f30f0 = nullptr;            // +0x30f0
};
static_assert(offsetof(Frame, view_setup_flags) == 0x190c);
static_assert(offsetof(Frame, flags) == 0x2ee2);
static_assert(offsetof(Frame, delta_time) == 0x3b40);

/// A camera record ([view+0x18] + n * 0x480; the view block's source).
struct alignas(16) Camera {
    uint8_t unk_0[0x30] = {};
    Raw<float> matrix[3][4];      // +0x30: I: a 3x4 whose last column is the camera position
    uint8_t unk_60[0x1c8] = {};   // +0x60: the hooks' camera block; +0x68.. copied into the scene
    Raw<float> unk_228;           // +0x228: sky_atmosphere_update's s0 (I: near)
    Raw<float> unk_22c;           // +0x22c: its s1 (I: far)
    uint8_t unk_230[0x250] = {};
};
static_assert(offsetof(Camera, matrix) == 0x30);
static_assert(offsetof(Camera, unk_60) == 0x60);
static_assert(offsetof(Camera, unk_228) == 0x228);
static_assert(offsetof(Camera, unk_22c) == 0x22c);

/// *[view+0x600]: the view's state V (engine).
struct alignas(16) ViewState {
    uint8_t unk_0[0x14] = {};
    Raw<uint32_t> flags_a;       // +0x14: ViewStateFlag
    uint8_t unk_18[0x14] = {};
    Raw<int32_t> count_a;        // +0x2c
    uint8_t unk_30[0xe4] = {};
    Raw<uint32_t> flags_b;       // +0x114: ViewStateFlag
    uint8_t unk_118[0x14] = {};
    Raw<int32_t> count_b;        // +0x12c
};
static_assert(offsetof(ViewState, flags_a) == 0x14);
static_assert(offsetof(ViewState, count_a) == 0x2c);
static_assert(offsetof(ViewState, flags_b) == 0x114);
static_assert(offsetof(ViewState, count_b) == 0x12c);

/// The view (a1[8]; engine).
struct alignas(16) View {
    uint8_t unk_0[0x8] = {};
    Raw<uint8_t> index;             // +0x8: the view index
    uint8_t unk_9[0x4df] = {};
    Raw<float> unk_4e8[2];          // +0x4e8: phase 1: 6, 7
    uint8_t unk_4f0[0xe0] = {};
    Raw<uint32_t> setup_flags;      // +0x5d0: ViewSetupFlag
    uint8_t unk_5d4[0x4f0b] = {};
    Raw<int8_t> record_3280_index;  // +0x54df
    Raw<uint8_t> camera_index;      // +0x54e0: the camera record of this view
    uint8_t unk_54e1[0x11f] = {};
    const Camera* cameras = nullptr;               // +0x18
    const void* state_object = nullptr;            // +0x600: null: none
    ViewState state;                               // *[+0x600] (valid when state_object)
};
static_assert(offsetof(View, index) == 0x8);
static_assert(offsetof(View, unk_4e8) == 0x4e8);
static_assert(offsetof(View, setup_flags) == 0x5d0);
static_assert(offsetof(View, record_3280_index) == 0x54df);
static_assert(offsetof(View, camera_index) == 0x54e0);

/// G = *[g_84c9e740]: the player / focus object (game logic).
struct alignas(16) Player {
    uint8_t unk_0[0x29c] = {};
    Raw<float> position[3];       // +0x29c: the player actor position (f_832c4c40 0x832c6e1c)
    Raw<float> height;            // +0x2a8: I: PlayerHeight
    Raw<float> unk_2ac;           // +0x2ac
    uint8_t unk_2b0[0x35] = {};
    Raw<uint8_t> rendering_mode;  // +0x2e5: 0: item unk_264 = 0.2
    uint8_t unk_2e6[0x1a] = {};
};
static_assert(offsetof(Player, position) == 0x29c);
static_assert(offsetof(Player, height) == 0x2a8);
static_assert(offsetof(Player, unk_2ac) == 0x2ac);
static_assert(offsetof(Player, rendering_mode) == 0x2e5);

/// *[g_84c9e898] (game logic).
struct alignas(16) E898Object {
    uint8_t unk_0[0x4d2] = {};
    Raw<uint8_t> flags;         // +0x4d2: bit 3: the stage mode becomes 3
    uint8_t unk_4d3[0x5] = {};
};
static_assert(offsetof(E898Object, flags) == 0x4d2);

/// A fog record (0x74 bytes; five on the stack, then copied to the volume fog's fog_sets).
struct alignas(16) FogRecord {
    Raw<uint32_t> unk_00;          // +0x0: four bytes 1
    Raw<uint8_t> unk_04;           // +0x4: 1
    Raw<uint8_t> unk_05;           // +0x5: 0
    Raw<uint8_t> unk_06;           // +0x6: 0 (+0x07 is never written: the game copies stack garbage)
    uint8_t unk_7[0x1] = {};
    Raw<float> unk_08;             // +0x8: 7 - 8a of unk_0c
    Raw<float> unk_0c[4];          // +0xc: WaterFogEntry unk_4c
    Raw<float> color_density;      // +0x1c: 7 - 8a of color
    Raw<float> color[4];           // +0x20: WaterFogEntry color
    Raw<float> unk_30;             // +0x30: unk_6c
    Raw<float> unk_34;             // +0x34
    Raw<float> mul_color_density;  // +0x38: 7 - 8a of mul_color
    Raw<float> mul_color[4];       // +0x3c: WaterFogEntry mul_color
    Raw<float> unk_4c[3];          // +0x4c
    Raw<float> unk_58[6];          // +0x58: unk_80, unk_88, unk_84, unk_5c, unk_64, unk_60
    Raw<float> unk_70;             // +0x70: 1
};
static_assert(offsetof(FogRecord, unk_00) == 0x0);
static_assert(offsetof(FogRecord, unk_04) == 0x4);
static_assert(offsetof(FogRecord, unk_05) == 0x5);
static_assert(offsetof(FogRecord, unk_06) == 0x6);
static_assert(offsetof(FogRecord, unk_08) == 0x8);
static_assert(offsetof(FogRecord, unk_0c) == 0xc);
static_assert(offsetof(FogRecord, color_density) == 0x1c);
static_assert(offsetof(FogRecord, color) == 0x20);
static_assert(offsetof(FogRecord, unk_30) == 0x30);
static_assert(offsetof(FogRecord, unk_34) == 0x34);
static_assert(offsetof(FogRecord, mul_color_density) == 0x38);
static_assert(offsetof(FogRecord, mul_color) == 0x3c);
static_assert(offsetof(FogRecord, unk_4c) == 0x4c);
static_assert(offsetof(FogRecord, unk_58) == 0x58);
static_assert(offsetof(FogRecord, unk_70) == 0x70);

/// The environment item ([scene+0x990] + view * 0x8d0): the procedural struct at +0x20, c6 gsys_environment at +0x1f0,
/// so the c6 word at env X is item +X-0x1f0 (docs/graphics/blocks-environment.md).
struct alignas(16) Item {
    uint8_t unk_0[0x20] = {};
    Raw<float> camera_position[4];                  // +0x20: the view camera's position, w = 1 (env 0x210)
    Raw<float> unk_30;                              // +0x30
    Raw<float> unk_34;                              // +0x34
    Raw<float> unk_38;                              // +0x38
    Raw<float> unk_3c;                              // +0x3c: the stage parameter's unk_346 != 0
    Raw<float> player_position[3];                  // +0x40: G +0x29c (env 0x230)
    Raw<float> player_height;                       // +0x4c: G +0x2a8 (I: PlayerHeight)
    Raw<float> fluid_grid[8];                       // +0x50: the fluid grid words (env 0x240)
    Raw<float> wind_speed;                          // +0x70: env 0x260
    Raw<float> wind_direction[3];                   // +0x74
    Raw<float> unk_80[4];                           // +0x80
    Raw<float> unk_90;                              // +0x90: b90 unk_18 * unk_28 (env 0x280)
    Raw<float> unk_94;                              // +0x94: 1 / unk_90, or 1e6
    uint8_t unk_98[0x8] = {};
    Raw<float> water_surface[4];                    // +0xa0
    Raw<float> time_hours;                          // +0xb0: env 0x2a0
    Raw<float> time_days;                           // +0xb4
    Raw<float> wind_clock;                          // +0xb8: env 0x2a8
    Raw<float> unk_bc;                              // +0xbc: G +0x2ac
    uint8_t unk_c0[0x20] = {};
    Raw<float> light_slots[8][4];                   // +0xe0: two vec4 per WaterFogType (env 0x2d0)
    Raw<float> water_fog_color[4];                  // +0x160: blended toward F (env 0x350)
    Raw<float> water_fog_far_density;               // +0x170
    Raw<float> unk_174;                             // +0x174
    Raw<float> unk_178[2];                          // +0x178: blended toward 0
    Raw<float> rain_exposure_rate;                  // +0x180: env 0x370
    Raw<float> humidity_wet_ratio;                  // +0x184
    Raw<float> rain_fall_intensity;                 // +0x188
    Raw<float> unk_18c;                             // +0x18c: 0
    uint8_t unk_190[0x10] = {};
    Raw<float> height_map_param0[4];                // +0x1a0: env 0x390
    Raw<float> height_map_param1[4];                // +0x1b0
    Raw<float> unk_1c0;                             // +0x1c0
    uint8_t unk_1c4[0xc] = {};
    Raw<float> static_depth_shadow_clamp_min;       // +0x1d0: env 0x3c0
    Raw<float> static_depth_shadow_clamp_max;       // +0x1d4
    Raw<float> unk_1d8;                             // +0x1d8
    Raw<float> unk_1dc;                             // +0x1dc
    Raw<float> cloud_shadow_fade_in_start;          // +0x1e0: env 0x3d0
    Raw<float> cloud_shadow_fade_in_range_inverse;  // +0x1e4
    uint8_t unk_1e8[0x8] = {};
    Raw<float> static_shadow[4];                    // +0x1f0: max(b, 0), e, b, e (env 0x3e0)
    Raw<float> local_shadow[6];                     // +0x200: the LocalDepthShadow words (env 0x3f0..0x404)
    Raw<float> unk_218;                             // +0x218: SceneRenderFlag::kItem218
    Raw<float> unk_21c;                             // +0x21c: SceneRenderFlag::kItem21c
    Raw<float> unk_220[3];                          // +0x220
    uint8_t unk_22c[0x4] = {};
    Raw<float> unk_230;                             // +0x230
    Raw<float> unk_234;                             // +0x234
    Raw<float> shadow_offset_viewz;                 // +0x238
    Raw<float> unk_23c;                             // +0x23c
    Raw<float> unk_240[4];                          // +0x240
    Raw<float> unk_250[4];                          // +0x250: env 0x440
    Raw<float> unk_260;                             // +0x260
    Raw<float> unk_264;                             // +0x264: 0.2 in rendering mode 0, else 0.5
    uint8_t unk_268[0x8] = {};
    Raw<float> unk_270[4];                          // +0x270
    uint8_t unk_280[0x20] = {};
    Raw<float> hemisphere_colors[8];                // +0x2a0: env 0x490
    Raw<float> caustics_dir[4];                     // +0x2c0: dir x t / cycle, the UV scale (env 0x4b0)
    Raw<float> caustics_color[4];                   // +0x2d0
    Raw<float> caustics_reflection_dir[4];          // +0x2e0
    Raw<float> caustics_reflection_color[4];        // +0x2f0
    Raw<float> unk_300;                             // +0x300: env 0x4f0
    Raw<float> ssr_intensity_scale;                 // +0x304: I
    uint8_t unk_308[0xc8] = {};
    Raw<float> unk_3d0;                             // +0x3d0: env 0x5c0
    Raw<float> unk_3d4;                             // +0x3d4
    Raw<float> unk_3d8;                             // +0x3d8: 1 / unk_3d4^4
    Raw<float> unk_3dc;                             // +0x3dc
    Raw<float> unk_3e0;                             // +0x3e0
    Raw<float> unk_3e4;                             // +0x3e4
    uint8_t unk_3e8[0x8] = {};
    Raw<float> sky_sun_direction[4];                // +0x3f0: env 0x5e0
    Raw<float> volume_fog_words[8];                 // +0x400
    Raw<float> unk_420;                             // +0x420: the frame f30 count - 1
    uint8_t unk_424[0xc] = {};
    Raw<float> unk_430[8];                          // +0x430: 0
    Raw<float> sky_fog_copy[18];                    // +0x450: copies of sky_fog pairs
    Raw<float> unk_498;                             // +0x498: the item's +0x648
    Raw<float> unk_49c;                             // +0x49c
    uint8_t unk_4a0[0x70] = {};
    Raw<float> unk_510[4];                          // +0x510
    uint8_t unk_520[0xd0] = {};
    Raw<float> unk_5f0[4];                          // +0x5f0: the sky fog words (env 0x400..0x45f) from here on
    Raw<float> sky_fog_scale;                       // +0x600: 1 / (fog_end - fog_start)
    Raw<float> sky_fog_offset;                      // +0x604: fog_start * scale
    Raw<float> unk_608;                             // +0x608
    Raw<float> unk_60c;                             // +0x60c
    Raw<float> unk_610;                             // +0x610
    Raw<float> unk_614;                             // +0x614
    Raw<float> unk_618;                             // +0x618
    Raw<float> unk_61c;                             // +0x61c
    Raw<float> unk_620;                             // +0x620
    Raw<float> unk_624;                             // +0x624
    Raw<float> unk_628;                             // +0x628: SceneEnvFlag::kNoSkyFog628: 0, else 1
    Raw<float> unk_62c;                             // +0x62c
    Raw<float> unk_630;                             // +0x630
    Raw<float> unk_634;                             // +0x634
    Raw<float> unk_638;                             // +0x638
    Raw<float> unk_63c;                             // +0x63c
    Raw<float> unk_640[4];                          // +0x640
    uint8_t unk_650[0x280] = {};
    const void* unk_08_object = nullptr;           // +0x08: phase 4's argument 3; its +0x38.. the fallback light position
    const void* unk_10_object = nullptr;           // +0x10: phase 4's argument 4
    float unk_08_position[3] = {};                 // [+0x08] +0x38, +0x3c, +0x40 (read only when unk_08_object)
};
static_assert(offsetof(Item, camera_position) == 0x20);
static_assert(offsetof(Item, unk_30) == 0x30);
static_assert(offsetof(Item, unk_34) == 0x34);
static_assert(offsetof(Item, unk_38) == 0x38);
static_assert(offsetof(Item, unk_3c) == 0x3c);
static_assert(offsetof(Item, player_position) == 0x40);
static_assert(offsetof(Item, player_height) == 0x4c);
static_assert(offsetof(Item, fluid_grid) == 0x50);
static_assert(offsetof(Item, wind_speed) == 0x70);
static_assert(offsetof(Item, wind_direction) == 0x74);
static_assert(offsetof(Item, unk_80) == 0x80);
static_assert(offsetof(Item, unk_90) == 0x90);
static_assert(offsetof(Item, unk_94) == 0x94);
static_assert(offsetof(Item, water_surface) == 0xa0);
static_assert(offsetof(Item, time_hours) == 0xb0);
static_assert(offsetof(Item, time_days) == 0xb4);
static_assert(offsetof(Item, wind_clock) == 0xb8);
static_assert(offsetof(Item, unk_bc) == 0xbc);
static_assert(offsetof(Item, light_slots) == 0xe0);
static_assert(offsetof(Item, water_fog_color) == 0x160);
static_assert(offsetof(Item, water_fog_far_density) == 0x170);
static_assert(offsetof(Item, unk_174) == 0x174);
static_assert(offsetof(Item, unk_178) == 0x178);
static_assert(offsetof(Item, rain_exposure_rate) == 0x180);
static_assert(offsetof(Item, humidity_wet_ratio) == 0x184);
static_assert(offsetof(Item, rain_fall_intensity) == 0x188);
static_assert(offsetof(Item, unk_18c) == 0x18c);
static_assert(offsetof(Item, height_map_param0) == 0x1a0);
static_assert(offsetof(Item, height_map_param1) == 0x1b0);
static_assert(offsetof(Item, unk_1c0) == 0x1c0);
static_assert(offsetof(Item, static_depth_shadow_clamp_min) == 0x1d0);
static_assert(offsetof(Item, static_depth_shadow_clamp_max) == 0x1d4);
static_assert(offsetof(Item, unk_1d8) == 0x1d8);
static_assert(offsetof(Item, unk_1dc) == 0x1dc);
static_assert(offsetof(Item, cloud_shadow_fade_in_start) == 0x1e0);
static_assert(offsetof(Item, cloud_shadow_fade_in_range_inverse) == 0x1e4);
static_assert(offsetof(Item, static_shadow) == 0x1f0);
static_assert(offsetof(Item, local_shadow) == 0x200);
static_assert(offsetof(Item, unk_218) == 0x218);
static_assert(offsetof(Item, unk_21c) == 0x21c);
static_assert(offsetof(Item, unk_220) == 0x220);
static_assert(offsetof(Item, unk_230) == 0x230);
static_assert(offsetof(Item, unk_234) == 0x234);
static_assert(offsetof(Item, shadow_offset_viewz) == 0x238);
static_assert(offsetof(Item, unk_23c) == 0x23c);
static_assert(offsetof(Item, unk_240) == 0x240);
static_assert(offsetof(Item, unk_250) == 0x250);
static_assert(offsetof(Item, unk_260) == 0x260);
static_assert(offsetof(Item, unk_264) == 0x264);
static_assert(offsetof(Item, unk_270) == 0x270);
static_assert(offsetof(Item, hemisphere_colors) == 0x2a0);
static_assert(offsetof(Item, caustics_dir) == 0x2c0);
static_assert(offsetof(Item, caustics_color) == 0x2d0);
static_assert(offsetof(Item, caustics_reflection_dir) == 0x2e0);
static_assert(offsetof(Item, caustics_reflection_color) == 0x2f0);
static_assert(offsetof(Item, unk_300) == 0x300);
static_assert(offsetof(Item, ssr_intensity_scale) == 0x304);
static_assert(offsetof(Item, unk_3d0) == 0x3d0);
static_assert(offsetof(Item, unk_3d4) == 0x3d4);
static_assert(offsetof(Item, unk_3d8) == 0x3d8);
static_assert(offsetof(Item, unk_3dc) == 0x3dc);
static_assert(offsetof(Item, unk_3e0) == 0x3e0);
static_assert(offsetof(Item, unk_3e4) == 0x3e4);
static_assert(offsetof(Item, sky_sun_direction) == 0x3f0);
static_assert(offsetof(Item, volume_fog_words) == 0x400);
static_assert(offsetof(Item, unk_420) == 0x420);
static_assert(offsetof(Item, unk_430) == 0x430);
static_assert(offsetof(Item, sky_fog_copy) == 0x450);
static_assert(offsetof(Item, unk_498) == 0x498);
static_assert(offsetof(Item, unk_49c) == 0x49c);
static_assert(offsetof(Item, unk_510) == 0x510);
static_assert(offsetof(Item, unk_5f0) == 0x5f0);
static_assert(offsetof(Item, sky_fog_scale) == 0x600);
static_assert(offsetof(Item, sky_fog_offset) == 0x604);
static_assert(offsetof(Item, unk_608) == 0x608);
static_assert(offsetof(Item, unk_60c) == 0x60c);
static_assert(offsetof(Item, unk_610) == 0x610);
static_assert(offsetof(Item, unk_614) == 0x614);
static_assert(offsetof(Item, unk_618) == 0x618);
static_assert(offsetof(Item, unk_61c) == 0x61c);
static_assert(offsetof(Item, unk_620) == 0x620);
static_assert(offsetof(Item, unk_624) == 0x624);
static_assert(offsetof(Item, unk_628) == 0x628);
static_assert(offsetof(Item, unk_62c) == 0x62c);
static_assert(offsetof(Item, unk_630) == 0x630);
static_assert(offsetof(Item, unk_634) == 0x634);
static_assert(offsetof(Item, unk_638) == 0x638);
static_assert(offsetof(Item, unk_63c) == 0x63c);
static_assert(offsetof(Item, unk_640) == 0x640);

/// The scene environment (a0 of scene_env_procedural_update). Scalars at their offsets (game logic: scene_env_wm_apply
/// 0x803da7d0 and wm_mgr_update 0x803ec480 write most); the engine pointers as host members.
struct alignas(16) Scene {
    uint8_t unk_0[0xd58] = {};
    Raw<float> hemisphere_colors[8];              // +0xd58: I: env 0x490..0x4ac
    Raw<float> unk_d78;                           // +0xd78
    Raw<float> unk_d7c;                           // +0xd7c
    Raw<float> caustics_clock;                    // +0xd80: t (f_8049a790 adds the frame step)
    Raw<float> lod_distance_offset;               // +0xd84: lod/instance_lod.h SceneLodSettings::distance_offset
    Raw<float> lod_fovy;                          // +0xd88: SceneLodSettings::fovy
    Raw<float> lod_distance_limit;                // +0xd8c: SceneLodSettings::distance_limit (phase 1 writes it)
    uint8_t unk_d90[0x4] = {};
    Raw<float> unk_d94;                           // +0xd94
    Raw<float> unk_d98;                           // +0xd98
    Raw<float> unk_d9c;                           // +0xd9c
    uint8_t unk_da0[0x10] = {};
    Raw<float> unk_db0;                           // +0xdb0
    uint8_t unk_db4[0x8] = {};
    Raw<float> unk_dbc;                           // +0xdbc
    uint8_t unk_dc0[0x4] = {};
    Raw<float> unk_dc4;                           // +0xdc4
    Raw<float> unk_dc8;                           // +0xdc8: 0 in rendering mode 1, else 1
    Raw<float> rain_exposure_rate;                // +0xdcc: palette value 0x5e RainExposureRate
    Raw<float> humidity_wet_ratio;                // +0xdd0: palette value 0x7e HumidityWetRatio
    Raw<float> blend_weight;                      // +0xdd4: the fog blend weight w (min(2 x palette value 0x65, 1))
    uint8_t unk_dd8[0x4] = {};
    Raw<float> unk_ddc;                           // +0xddc
    Raw<float> unk_de0;                           // +0xde0
    uint8_t unk_de4[0x4] = {};
    Raw<float> unk_de8;                           // +0xde8
    Raw<float> wind_direction[3];                 // +0xdec
    Raw<float> wind_speed;                        // +0xdf8
    uint8_t unk_dfc[0x24] = {};
    Raw<uint64_t> render_flags;                   // +0xe20: SceneRenderFlag
    uint8_t unk_e28[0x8] = {};
    Raw<uint32_t> lod_flags;                      // +0xe30: SceneLodFlag
    Raw<uint32_t> env_flags;                      // +0xe34: SceneEnvFlag
    uint8_t unk_e38[0x20] = {};
    Raw<float> base_frame_size;                   // +0xe58: the BaseResolution-clamped frame size
    Raw<float> resolution_scale;                  // +0xe5c: scene_resolution_update
    uint8_t unk_e60[0x8] = {};
    Raw<float> unk_e68;                           // +0xe68
    uint8_t unk_e6c[0xc] = {};
    Raw<float> caustics_intensity;                // +0xe78
    Raw<float> caustics_reflection_intensity;     // +0xe7c
    Raw<uint8_t> caustics_override;               // +0xe80: kByteTrue: the next three replace the parameters
    uint8_t unk_e81[0x3] = {};
    Raw<uint32_t> caustics_frame_cycle_override;  // +0xe84: an integer
    Raw<float> caustics_dir_override[3];          // +0xe88
    uint8_t unk_e94[0x1c] = {};
    Raw<float> ssr_intensity_scale;               // +0xeb0: I: palette value 0x3a
    Raw<float> time_hours;                        // +0xeb4: the world clock in hours (scene_env_wm_apply)
    Raw<float> wind_clock;                        // +0xeb8: this update's own history
    Raw<float> unk_ebc[4];                        // +0xebc
    uint8_t unk_ecc[0x4] = {};
    Raw<float> unk_ed0;                           // +0xed0
    Raw<float> unk_ed4[4];                        // +0xed4
    uint8_t unk_ee4[0xc] = {};
    Raw<float> unk_ef0;                           // +0xef0
    Raw<float> unk_ef4;                           // +0xef4
    uint8_t unk_ef8[0x10] = {};
    uint8_t camera_copy_68[0x40] = {};            // +0xf08: the camera record's +0x68..+0xa7
    uint8_t camera_copy_a8[0x60] = {};            // +0xf48: +0xa8..+0x107
    uint8_t camera_copy_108[0x120] = {};          // +0xfa8: +0x108..+0x227
    uint8_t camera_copy_228[0xa2] = {};           // +0x10c8: +0x228..+0x2c9
    uint8_t unk_116a[0xe] = {};
    Raw<uint8_t> flags_1178;                      // +0x1178: SceneFlag1178
    uint8_t unk_1179[0x27] = {};
    Raw<uint8_t> unk_11a0;                        // +0x11a0
    Raw<uint8_t> unk_11a1;                        // +0x11a1
    Raw<uint8_t> unk_11a2;                        // +0x11a2
    Raw<uint8_t> unk_11a3;                        // +0x11a3
    uint8_t unk_11a4[0x31] = {};
    Raw<uint8_t> static_depth_shadow_on;          // +0x11d5: kByteTrue: on (the camera copy's +0x22d, I)
    uint8_t unk_11d6[0x31a] = {};
    Raw<float> unk_14f0;                          // +0x14f0: written: 0 or 1
    uint8_t unk_14f4[0x4] = {};
    Raw<float> unk_14f8;                          // +0x14f8
    uint8_t unk_14fc[0xc] = {};
    Raw<float> static_depth_shadow_clamp_min;     // +0x1508
    Raw<float> static_depth_shadow_clamp_max;     // +0x150c
    uint8_t unk_1510[0x18] = {};
    Raw<float> cloud_shadow_fade_in_start;        // +0x1528
    Raw<float> cloud_shadow_fade_in_range;        // +0x152c
    uint8_t unk_1530[0x4] = {};
    Raw<float> unk_1534;                          // +0x1534
    uint8_t unk_1538[0x4] = {};
    Raw<StageMode> stage_mode;                    // +0x153c
    Raw<float> unk_1540;                          // +0x1540: used when unk_1544 is kByteTrue
    Raw<uint8_t> unk_1544;                        // +0x1544
    uint8_t unk_1545[0x10] = {};
    Raw<uint8_t> unk_1555;                        // +0x1555
    uint8_t unk_1556[0x9b] = {};
    Raw<uint8_t> unk_15f1;                        // +0x15f1: bit 0: frame FrameFlag::kUnk1
    Raw<uint8_t> unk_15f2;                        // +0x15f2: bit 0: the same
    uint8_t unk_15f3[0xd] = {};
    const void* cascade_object = nullptr;          // +0xb28: the cascade records' owner
    uint32_t cascade_count = 0;                    // [+0xb28]+0x10
    CascadeRecord* cascades = nullptr;             // [+0xb28]+0x18
    Sun* sun = nullptr;                            // +0xb30
    SunViewRecord* sun_views = nullptr;            // [+0xb30]+0x18
    const void* phase3_object = nullptr;           // +0xb60: phase 3's argument
    Fluid* fluid = nullptr;                        // +0xb68
    const void* b78_object = nullptr;              // +0xb78
    uint32_t b78_count = 0;                        // [+0xb78]+8
    const B78Record* b78_records = nullptr;        // [+0xb78]+0x10
    const B90Object* b90 = nullptr;                // +0xb90
    const void* phase4_object = nullptr;           // +0xba0: phase 4's argument (and f_80499c70's / f_80366e00's)
    LocalDepthShadow* local_shadow = nullptr;      // +0xba8
    C00Object* c00 = nullptr;                      // +0xc00
    C10Object* c10 = nullptr;                      // +0xc10
    const void* view_blocks = nullptr;             // +0xc18: the small view blocks' owner (its mutex at +0x28)
    int32_t view_block_count = 0;                  // [+0xc18]+0x18
    void* const* view_block_list = nullptr;        // [+0xc18]+0x20
    VolumeFog* volume_fog = nullptr;               // +0xc50
    VolumeFogContext* volume_fog_context = nullptr;  // [+0xc50]+0x1250
    const WaterSurface* water_surface = nullptr;   // +0xc58
    const C60Object* c60 = nullptr;                // +0xc60
    Sky* sky_source = nullptr;                     // +0xc98
    Sky* sky = nullptr;                            // +0xca0: the per-frame copy
    void* ca8_object = nullptr;                    // +0xca8
    Ca8Object* ca8 = nullptr;                      // *[+0xca8]
    Ca8Record* ca8_records = nullptr;              // [+0xca8]+0x1c8
    const ParamNode* env_param = nullptr;          // [[+0xd28]+0x150]: P
    const ParamNode* lod_param = nullptr;          // [[+0xd50]+0x150]: the ModelLodParam
    const void* ef8_object = nullptr;              // +0xef8
    uint32_t item_count = 0;                       // +0x988
    Item* items = nullptr;                         // +0x990
    const LightState* light_state = nullptr;       // +0x9a8: null: none
};
static_assert(offsetof(Scene, hemisphere_colors) == 0xd58);
static_assert(offsetof(Scene, unk_d78) == 0xd78);
static_assert(offsetof(Scene, unk_d7c) == 0xd7c);
static_assert(offsetof(Scene, caustics_clock) == 0xd80);
static_assert(offsetof(Scene, lod_distance_offset) == 0xd84);
static_assert(offsetof(Scene, lod_fovy) == 0xd88);
static_assert(offsetof(Scene, lod_distance_limit) == 0xd8c);
static_assert(offsetof(Scene, unk_d94) == 0xd94);
static_assert(offsetof(Scene, unk_d98) == 0xd98);
static_assert(offsetof(Scene, unk_d9c) == 0xd9c);
static_assert(offsetof(Scene, unk_db0) == 0xdb0);
static_assert(offsetof(Scene, unk_dbc) == 0xdbc);
static_assert(offsetof(Scene, unk_dc4) == 0xdc4);
static_assert(offsetof(Scene, unk_dc8) == 0xdc8);
static_assert(offsetof(Scene, rain_exposure_rate) == 0xdcc);
static_assert(offsetof(Scene, humidity_wet_ratio) == 0xdd0);
static_assert(offsetof(Scene, blend_weight) == 0xdd4);
static_assert(offsetof(Scene, unk_ddc) == 0xddc);
static_assert(offsetof(Scene, unk_de0) == 0xde0);
static_assert(offsetof(Scene, unk_de8) == 0xde8);
static_assert(offsetof(Scene, wind_direction) == 0xdec);
static_assert(offsetof(Scene, wind_speed) == 0xdf8);
static_assert(offsetof(Scene, render_flags) == 0xe20);
static_assert(offsetof(Scene, lod_flags) == 0xe30);
static_assert(offsetof(Scene, env_flags) == 0xe34);
static_assert(offsetof(Scene, base_frame_size) == 0xe58);
static_assert(offsetof(Scene, resolution_scale) == 0xe5c);
static_assert(offsetof(Scene, unk_e68) == 0xe68);
static_assert(offsetof(Scene, caustics_intensity) == 0xe78);
static_assert(offsetof(Scene, caustics_reflection_intensity) == 0xe7c);
static_assert(offsetof(Scene, caustics_override) == 0xe80);
static_assert(offsetof(Scene, caustics_frame_cycle_override) == 0xe84);
static_assert(offsetof(Scene, caustics_dir_override) == 0xe88);
static_assert(offsetof(Scene, ssr_intensity_scale) == 0xeb0);
static_assert(offsetof(Scene, time_hours) == 0xeb4);
static_assert(offsetof(Scene, wind_clock) == 0xeb8);
static_assert(offsetof(Scene, unk_ebc) == 0xebc);
static_assert(offsetof(Scene, unk_ed0) == 0xed0);
static_assert(offsetof(Scene, unk_ed4) == 0xed4);
static_assert(offsetof(Scene, unk_ef0) == 0xef0);
static_assert(offsetof(Scene, unk_ef4) == 0xef4);
static_assert(offsetof(Scene, camera_copy_68) == 0xf08);
static_assert(offsetof(Scene, camera_copy_a8) == 0xf48);
static_assert(offsetof(Scene, camera_copy_108) == 0xfa8);
static_assert(offsetof(Scene, camera_copy_228) == 0x10c8);
static_assert(offsetof(Scene, flags_1178) == 0x1178);
static_assert(offsetof(Scene, unk_11a0) == 0x11a0);
static_assert(offsetof(Scene, unk_11a1) == 0x11a1);
static_assert(offsetof(Scene, unk_11a2) == 0x11a2);
static_assert(offsetof(Scene, unk_11a3) == 0x11a3);
static_assert(offsetof(Scene, static_depth_shadow_on) == 0x11d5);
static_assert(offsetof(Scene, unk_14f0) == 0x14f0);
static_assert(offsetof(Scene, unk_14f8) == 0x14f8);
static_assert(offsetof(Scene, static_depth_shadow_clamp_min) == 0x1508);
static_assert(offsetof(Scene, static_depth_shadow_clamp_max) == 0x150c);
static_assert(offsetof(Scene, cloud_shadow_fade_in_start) == 0x1528);
static_assert(offsetof(Scene, cloud_shadow_fade_in_range) == 0x152c);
static_assert(offsetof(Scene, unk_1534) == 0x1534);
static_assert(offsetof(Scene, stage_mode) == 0x153c);
static_assert(offsetof(Scene, unk_1540) == 0x1540);
static_assert(offsetof(Scene, unk_1544) == 0x1544);
static_assert(offsetof(Scene, unk_1555) == 0x1555);
static_assert(offsetof(Scene, unk_15f1) == 0x15f1);
static_assert(offsetof(Scene, unk_15f2) == 0x15f2);

/// The guest globals the update reads (pointers already dereferenced)
struct Globals {
    const Player* player = nullptr;              // *[g_84c9e740] (G)
    const void* handle_owner = nullptr;          // *[g_84c9e8a0] (X)
    ParamHandle* handle = nullptr;               // [X+0x38] (H), null: none
    const FlagTable* flag_table = nullptr;       // *[g_84c9e180] (T)
    const E898Object* e898 = nullptr;            // *[g_84c9e898]
    const void* event = nullptr;                 // *[g_84c9e090], null: none (the running cutscene)
    const void* event_name_object = nullptr;     // [*g_84c9e090 + 0x68]: the event name string object
    char* event_name = nullptr;                  // its buffer [+8]
    int32_t event_name_size = 0;                 // its size [+0x10]
    const void* light_set_owner = nullptr;       // *[g_84c9e870]: light_set_consume's a0
    ReleaseQueue* release_queue = nullptr;       // *[g_84ca0448]
    const void* caster_fallback = nullptr;       // *[g_84cb5848]
    const void* view_setup_a = nullptr;          // [g_84c9dee0] (view_setup_refresh's a5)
    const void* view_setup_b = nullptr;          // [g_84ca9d50] (view_setup_refresh's a6)
    bool event_name_is_literal = false;          // event_name == &"Dm_SY_Ocarina" (g_83cb8b71)
};

}  // namespace hr::port::env
