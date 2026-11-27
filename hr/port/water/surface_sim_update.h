// Verified against 0x8048d9a0..0x8048e938, the getters 0x8048e940, 0x8048e9a0, 0x8048d940, 0x8048f3f0, 0x8048f450 and
//   the parent functions 0x80839480, 0x80839a90, 0x831db490, 0x82bf1860 by line on 2026-11-27: 2 deviations fixed (the
//   WaterSurfaceSimulationParam walks and water_sim_param_normal_height cast to their own type, not the env node's:
//   kWaterSimParam; the stage handle's release decrements again when its count is no longer 1 at the final cas).
//   Differential test: tests/water_surface_sim_update.
//
// Translation unit: water_surface_sim_update 0x8048d9a0 (999 instructions) with the parameter getters next to it
// (water_sim_param_normal_height 0x8048e940, scene_stage_param_word_2c4 0x8048e9a0, scene_stage_param_name 0x8048d940,
// scene_env_param_string_38 0x8048f3f0, scene_param_int_sum 0x8048f450: 23 / 23 / 23 / 23 / 34 instructions, the getters of the
// scene environment's unit 0x8048d940..0x8048f4d8), and the four parent functions (one logic with three type statics,
// other units: see sim_param_parent) the getters call. docs/graphics/water.md "The cUBO" describes the result.
//
// water_surface_sim_update(sim, frame, view) runs from scene_env_procedural_update (0x804947d8, port/env/env_update.cpp
// calls it as a hook) with the water surface simulation [scene+0xc58]. When the sim is set up (b[sim+0xc] == 1) (C):
//   1. sim flags bit 6 (0x8048d9e8..0x8048da34): set when bit 5 is clear; else set when bit 9 of
//      (w[[g_84c9e878]+0x120] | w[A+0x2fc]) or f[[g_84c9e740]+0x2b0] <= 16, else (also on NaN: b.hi) cleared (A = [g_84c9e870]).
//   2. the view's record R = [sim+0x28] + 0x8b8·v (v = b[view+8], 0 when not below w[sim+0x20]); the water height
//      w[A+0x468], or f[A+0x3ac] when that word is the default NaN 0x7fc00000 (R+0x8b4 = 0, else 1; a word that turns
//      to the default NaN between the two reads is zeroed in A and gives 0).
//   3. the camera named "Main" (f_8035a0f0 on [g_84c9e888]); none: return. Its record [cam+8]: eye +0x38, look +0x44.
//      d = normalise(look - eye) (0 at or under g_83e604ac, rescaled by g_83e60ccc when the length is infinite);
//      R+0x8a8 = eye.x + 8 d.x, R+0x8b0 = eye.z + 8 d.z (fmadd), R+0x8ac the height.
//   4. P = [[sim+0x1e8]+0x150] (WaterSurfaceSimulationParam; each field through its own-byte parent walk): the floor
//      of the centre (fcvtzs, minus 1 when below 0 and not whole, or NaN) at R+0x898, minus 8 at R+0x8a0 (the old
//      origin is kept for the delta); f = SimulationSpeed / SubStep, 0 when |f[frame+0x1b30]| <= g_83e61234 (not on
//      NaN). f == 0: flags |= 0x10 and return.
//   5. the scene scale s: 4, or by the stage ([[[g_84c9e8a0]+0x38]+0x150], after its kStageParam cast; its refcount
//      +0x164 held around the reads): 1 for HyruleField_Adult / _Child, 2 for KakarikoVillage / Dungeon, else the
//      environment node's int (scene_param_int_sum of [node+0x168]'s +0x40 after its walk) or 4 when that node's string +0x38
//      is empty; 10 when [[g_84c9e090]+0x68] is set.
//   6. the cUBO (0x80 bytes, docs/graphics/water.md) on the stack; when the stage is there, its words 0x50..0x6f from
//      scene_env_height_map_params (the height, the walked node's [+0x168]) and flags bit 2 = (scene_stage_param_word_2c4 ==
//      0xf). The record's cUBO block (+0x810) flips its copy, the copy's CPU address goes to R+0x828, the 0x80 bytes are
//      copied there and the range flushed when the pool is CPU-cached.
//   7. sim+0x1e0 += f; sim+0x1c0 / +0x1c4 = the origin / 16, +0x1c8 / +0x1cc = 1/16; flags |= 8.
// The cUBO words the code does not write (0x7c always, 0x50..0x6f without the stage) are the caller's stack residue:
// the port leaves the frame's bytes as passed in. (C: the frame is sp - 0x120, the cUBO sp+8..+0x87; the only stores
// into it are 0x8048da84 (sp+8, the "Main" pointer, overwritten by 0x8048de74), 0x8048de74..0x8048e04c (all words but
// 0x50..0x6f and 0x7c) and scene_env_height_map_params' two outputs (sp+0x58 / +0x68); the callees' frames lie below.)
//
// Float arithmetic: port/math/a64_arith.h (the A64 NaN results; the tests give NaN and inf cameras and parameters).
//
// Inputs (engine state and game logic, from captures): the sim (+0x8, +0xc, +0x20, +0x28, +0x1e0, +0x1e8 and the
// records' cUBO blocks: water_surface_sim_init 0x809e58d0), the frame's +0x1b30 (I: the frame time), the view byte, the
// globals (the water height object A, the Main camera, the stage holder, [g_84c9e878] / [g_84c9e740] / [g_84c9e090],
// the release queue [g_84ca0448]), the parameter objects. U: what [g_84c9e870] / [g_84c9e878] / [g_84c9e740] /
// [g_84c9e090] are.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::water {

// ---- the image's constants ------------------------------------------------------------------------------------------

/// g_83e604ac: the direction's length at or under which d = 0
inline constexpr uint32_t kDirEpsilonBits = 0x29cccccd;     // 9.094947e-14
/// g_83e60ccc: the rescale of an infinite length's components
inline constexpr uint32_t kDirRescaleBits = 0x1f13cd3b;     // 3.1298223e-20
/// g_83e61234: |frame time| at or under which the sim is paused (f = 0)
inline constexpr uint32_t kPauseEpsilonBits = 0x38d1b717;   // 1e-4
/// The default NaN that marks "no water height" (mov w9, #0x7fc00000 at 0x8048da58)
inline constexpr uint32_t kNoHeight = 0x7fc00000;
/// The step of the grid centre along d (fmov s3, #8.0) and the origin's offset from its floor (sub #8)
inline constexpr float kLookAhead = 8.0f;
inline constexpr int32_t kOriginOffset = 8;
/// The bounded string compare's length (mov w9, #1; movk #0x40, lsl #16: 0x400001)
inline constexpr uint64_t kNameCompareLimit = 0x400001;

/// The image's string literals the function takes (compared by pointer, then by bytes)
inline constexpr uint64_t kNameMain = 0x83de7946;              // "Main"
inline constexpr uint64_t kNameHyruleFieldAdult = 0x83d056b9;  // "HyruleField_Adult"
inline constexpr uint64_t kNameHyruleFieldChild = 0x83cba692;  // "HyruleField_Child"
inline constexpr uint64_t kNameKakarikoVillage = 0x83cf9938;   // "KakarikoVillage"
inline constexpr uint64_t kNameDungeon = 0x83e0675c;           // "Dungeon"

/// Bits of WaterSurfaceSim::flags (w[sim+8])
namespace WaterSimFlag {
inline constexpr uint32_t kVariation3 = 1u << 2;   // the substeps take variation 3 / 2 (written here)
inline constexpr uint32_t kRun = 1u << 3;          // the gate runs the sim (set here when f != 0, cleared by the gate)
inline constexpr uint32_t kPaused = 1u << 4;       // set here when f == 0
inline constexpr uint32_t kBit5 = 1u << 5;         // (water_surface_sim_init sets it; U)
inline constexpr uint32_t kBit6 = 1u << 6;         // (written here; U)
}  // namespace WaterSimFlag

// ---- the parameter objects (exact layout of the fields read) --------------------------------------------------------

/// A parameter node's parent link (the control block node+0x18 points at)
struct ParamLinkBlock {
    const void* object;            // +0x00: the parent object (cast by its vfunc 0)
    uint8_t unk_8[4];
    uint32_t generation;           // +0x0c
};

/// The parent link fields every parameter node has (+0x10 / +0x18 / +0x20)
struct ParamHeader {
    const uint64_t* vtable;        // +0x00
    uint8_t unk_8[8];
    uint64_t has_parent;           // +0x10: 0: no parent
    const ParamLinkBlock* link;    // +0x18
    uint32_t generation;           // +0x20: the parent's generation as linked
};
static_assert(offsetof(ParamHeader, has_parent) == 0x10);
static_assert(offsetof(ParamHeader, generation) == 0x20);

/// P = [[sim+0x1e8]+0x150]: game::gfx::WaterSurfaceSimulationParam (names: water_sim_param_fields_visit 0x831da060)
struct WaterSimParam {
    ParamHeader h;
    uint8_t unk_28[0x10];
    float height_damping;          // +0x38 HeightDamping
    float height_diff;             // +0x3c HeightDiff
    float normal_height;           // +0x40 NormalHeight (through water_sim_param_normal_height)
    uint32_t normal_offset;        // +0x44 NormalOffset (int; copied as a word)
    float simulation_speed;        // +0x48 SimulationSpeed
    int32_t sub_step;              // +0x4c SubStep
    float velocity_damping;        // +0x50 VelocityDamping
    float velocity_diff;           // +0x54 VelocityDiff
    float water_depth;             // +0x58 WaterDepth
    uint8_t unk_5c[0x10];
    uint8_t own[9];                // +0x6c: the own bytes (bit 0: the field is set here), see WaterSimParamOwn
};
static_assert(offsetof(WaterSimParam, height_damping) == 0x38);
static_assert(offsetof(WaterSimParam, water_depth) == 0x58);
static_assert(offsetof(WaterSimParam, own) == 0x6c);

/// The own byte offsets in WaterSimParam
namespace WaterSimParamOwn {
inline constexpr uint32_t kVelocityDamping = 0x6c;
inline constexpr uint32_t kHeightDamping = 0x6d;
inline constexpr uint32_t kSubStep = 0x6e;
inline constexpr uint32_t kSimulationSpeed = 0x6f;
inline constexpr uint32_t kVelocityDiff = 0x70;
inline constexpr uint32_t kHeightDiff = 0x71;
inline constexpr uint32_t kWaterDepth = 0x72;
inline constexpr uint32_t kNormalHeight = 0x73;
inline constexpr uint32_t kNormalOffset = 0x74;
}  // namespace WaterSimParamOwn

/// [sim+0x1e8] (U: a resource holder)
struct WaterSimParamHolder {
    uint8_t unk_0[0x150];
    WaterSimParam* param;          // +0x150
};
static_assert(offsetof(WaterSimParamHolder, param) == 0x150);

/// The int parameter scene_param_int_sum reads (the environment node's +0x40)
struct IntParam {
    const uint64_t* vtable;        // +0x00: [vtable+0x80] the value getter
    uint8_t unk_8[8];
    const IntParam* parent;        // +0x10: added in
    uint8_t unk_18[0xc];
    int32_t value;                 // +0x24: the defaults' value
};
static_assert(offsetof(IntParam, parent) == 0x10);
static_assert(offsetof(IntParam, value) == 0x24);

/// The stage node's environment node ([stage node+0x168])
struct EnvNode {
    ParamHeader h;
    uint8_t unk_28[0x10];
    const char* string_38;         // +0x38: (scene_env_param_string_38; own byte +0x88)
    IntParam int_40;               // +0x40: the scene scale (scene_param_int_sum)
    uint8_t unk_68[0x1e];
    uint8_t own_86;                // +0x86: the walk before scene_param_int_sum
    uint8_t unk_87;
    uint8_t own_88;                // +0x88: string_38's own byte
};
static_assert(offsetof(EnvNode, string_38) == 0x38);
static_assert(offsetof(EnvNode, int_40) == 0x40);
static_assert(offsetof(EnvNode, own_86) == 0x86);
static_assert(offsetof(EnvNode, own_88) == 0x88);

/// The stage's parameter node ([stage+0x150]; kStageParam)
struct StageNode {
    ParamHeader h;                 // +0x00: vtable +0x60 the hash seed
    uint8_t unk_28[0xd8];
    const char* name;              // +0x100: the stage name (scene_stage_param_name; own byte +0x371)
    uint8_t unk_108[0x60];
    const EnvNode* env;            // +0x168
    uint8_t unk_170[0x154];
    uint32_t word_2c4;             // +0x2c4: (scene_stage_param_word_2c4; own byte +0x3b9): 0xf picks variation 3
    uint8_t unk_2c8[0xa9];
    uint8_t own_371;               // +0x371
    uint8_t unk_372[0x47];
    uint8_t own_3b9;               // +0x3b9
    uint8_t unk_3ba[0xb];
    uint8_t own_3c5;               // +0x3c5: the walk to the node whose env is used
};
static_assert(offsetof(StageNode, name) == 0x100);
static_assert(offsetof(StageNode, env) == 0x168);
static_assert(offsetof(StageNode, word_2c4) == 0x2c4);
static_assert(offsetof(StageNode, own_371) == 0x371);
static_assert(offsetof(StageNode, own_3b9) == 0x3b9);
static_assert(offsetof(StageNode, own_3c5) == 0x3c5);

/// [[g_84c9e8a0]+0x38]: the stage (a parameter handle with a refcount)
struct StageHandle {
    const void* vtable;            // +0x00
    uint8_t unk_8[0x30];
    char* name_buffer;             // +0x38: terminated at +0x40 - 1 on release
    int32_t name_length;           // +0x40 (ldrsw)
    uint8_t unk_44[0x10c];
    const StageNode* node;         // +0x150
    uint8_t unk_158[0xc];
    int32_t refcount;              // +0x164
};
static_assert(offsetof(StageHandle, name_buffer) == 0x38);
static_assert(offsetof(StageHandle, node) == 0x150);
static_assert(offsetof(StageHandle, refcount) == 0x164);

/// [g_84c9e8a0]
struct StageHolder {
    uint8_t unk_0[0x38];
    StageHandle* stage;            // +0x38
};
static_assert(offsetof(StageHolder, stage) == 0x38);

/// [g_84ca0448]: the parameter release queue (the same as env's)
struct ReleaseQueue {
    uint8_t unk_0[0x18];
    const void* filter;            // +0x18: vfunc +0x20 (filter, handle) -> bit 0 accepts
    uint8_t unk_20[0x40];
    int32_t capacity;              // +0x60 (a power of two, I)
    uint8_t unk_64[4];
    uint64_t* ring;                // +0x68
    uint32_t head;                 // +0x70
    uint32_t tail;                 // +0x74
};
static_assert(offsetof(ReleaseQueue, capacity) == 0x60);
static_assert(offsetof(ReleaseQueue, head) == 0x70);

// ---- the sim and its inputs -----------------------------------------------------------------------------------------

/// An agl uniform block's fields (the record's cUBO, rec+0x810; the same object as view::ViewBlock, exact here)
struct SimBlockMemberEntry { uint32_t count; uint32_t offset; };      // offset at +4
struct SimBlockLayout { const SimBlockMemberEntry* entries; };        // [layout]
struct SimBlockMemoryInner { uint8_t unk_0[0x100]; uint64_t cpu_base; };
struct SimBlockMemory { uint8_t unk_0[0x10]; const SimBlockMemoryInner* inner; };
struct SimUniformBlock {
    const uint64_t* vtable;        // +0x00: [vtable+0x28] the alignment
    uint8_t unk_8[8];
    const SimBlockLayout* layout;  // +0x10
    uint64_t current_cpu;          // +0x18
    uint64_t offset;               // +0x20
    uint8_t unk_28[8];
    uint64_t pool;                 // +0x30: the NVN memory pool (0: no flush)
    const SimBlockMemory* memory;  // +0x38
    uint32_t copy_size;            // +0x40
    uint8_t unk_44[4];
    uint16_t copy_stride;          // +0x48
    uint8_t copy_state;            // +0x4a: low nibble the count, high the current copy
    uint8_t unk_4b[5];
};
static_assert(offsetof(SimUniformBlock, pool) == 0x30);
static_assert(offsetof(SimUniformBlock, copy_state) == 0x4a);
static_assert(sizeof(SimUniformBlock) == 0x50);

/// A per-view record ([sim+0x28] + 0x8b8·v; water_surface_sim_init 0x809e58d0 lists the textures)
struct WaterSimRecord {
    uint8_t unk_0[0x810];
    SimUniformBlock cubo;          // +0x810: cUBO (one 0x80-byte member)
    uint8_t unk_860[0x38];
    int32_t floor_x, floor_z;      // +0x898: floor of the grid centre
    int32_t origin_x, origin_z;    // +0x8a0: floor - 8
    float centre_x;                // +0x8a8
    float height;                  // +0x8ac: the water height used
    float centre_z;                // +0x8b0
    uint8_t has_height;            // +0x8b4: 1: A+0x468 was set
    uint8_t unk_8b5[3];
};
static_assert(offsetof(WaterSimRecord, cubo) == 0x810);
static_assert(offsetof(WaterSimRecord, floor_x) == 0x898);
static_assert(offsetof(WaterSimRecord, has_height) == 0x8b4);
static_assert(sizeof(WaterSimRecord) == 0x8b8);

/// x0 = [scene+0xc58]: "water_surface_simulation" (water_surface_sim_ctor 0x80ecc740)
struct WaterSurfaceSim {
    uint8_t unk_0[8];
    uint32_t flags;                // +0x08: see WaterSimFlag
    uint8_t state;                 // +0x0c: 1: set up
    uint8_t unk_d[0x13];
    uint32_t view_count;           // +0x20
    uint8_t unk_24[4];
    WaterSimRecord* records;       // +0x28
    uint8_t unk_30[0x190];
    float words[4];                // +0x1c0: origin / 16 (x, z), 1/16, 1/16 (c6's water_surface)
    uint8_t unk_1d0[0x10];
    float time;                    // +0x1e0: the sum of f
    float timer;                   // +0x1e4: (the gate's)
    const WaterSimParamHolder* param_holder;   // +0x1e8
};
static_assert(offsetof(WaterSurfaceSim, records) == 0x28);
static_assert(offsetof(WaterSurfaceSim, words) == 0x1c0);
static_assert(offsetof(WaterSurfaceSim, time) == 0x1e0);
static_assert(offsetof(WaterSurfaceSim, param_holder) == 0x1e8);

/// x1 (the frame; U: its type)
struct SimFrame {
    uint8_t unk_0[0x1b30];
    float time_step;               // +0x1b30 (I: the frame time)
};
static_assert(offsetof(SimFrame, time_step) == 0x1b30);

/// x2 (the view)
struct SimView {
    uint8_t unk_0[8];
    uint8_t index;                 // +0x08
};

/// [g_84c9e870] (U): the water height
struct WaterHeightSource {
    uint8_t unk_0[0x2fc];
    uint32_t flags_2fc;            // +0x2fc: bit 9 with [g_84c9e878]+0x120's
    uint8_t unk_300[0xac];
    float height_default;          // +0x3ac
    uint8_t unk_3b0[0xb8];
    uint32_t height;               // +0x468: kNoHeight: none (float bits)
};
static_assert(offsetof(WaterHeightSource, flags_2fc) == 0x2fc);
static_assert(offsetof(WaterHeightSource, height_default) == 0x3ac);
static_assert(offsetof(WaterHeightSource, height) == 0x468);

struct SimObject878 { uint8_t unk_0[0x120]; uint32_t flags_120; };
struct SimObject740 { uint8_t unk_0[0x2b0]; float value_2b0; };
struct SimObject090 { uint8_t unk_0[0x68]; uint64_t word_68; };

/// The camera f_8035a0f0 returns: [cam+8] its record
struct CameraRecord {
    uint8_t unk_0[0x38];
    float eye[3];                  // +0x38
    float look[3];                 // +0x44
};
static_assert(offsetof(CameraRecord, look) == 0x44);
struct NamedCamera {
    uint8_t unk_0[8];
    const CameraRecord* record;    // +0x08
};

/// The globals the function loads (each the address of the variable: the engine reads the variable at each use)
struct WaterSimGlobals {
    WaterHeightSource* const* height_source;    // g_84c9e870
    const SimObject878* const* object_878;      // g_84c9e878
    const SimObject740* const* object_740;      // g_84c9e740
    const void* const* camera_manager;          // g_84c9e888
    const StageHolder* const* stage_holder;     // g_84c9e8a0
    const SimObject090* const* object_090;      // g_84c9e090
    ReleaseQueue* const* release_queue;         // g_84ca0448
};

/// The cUBO as the stack frame sp+8 holds it (0x80 bytes, copied whole)
struct SimCubo {
    float delta[2];                // 0x00: (new - old origin) x 16
    float origin[2];               // 0x08: origin x 16
    float velocity_damping;        // 0x10: f (VelocityDamping - 1) + 1
    float height_damping;          // 0x14
    float step;                    // 0x18: f
    uint32_t normal_offset;        // 0x1c
    float time;                    // 0x20: sim+0x1e0 before this frame's f
    float velocity_diff;           // 0x24
    float height_diff;             // 0x28
    float one;                     // 0x2c
    float normal_height8;          // 0x30: NormalHeight x 8
    uint32_t zero_34;              // 0x34
    float water_depth;             // 0x38
    float scale;                   // 0x3c: s
    uint32_t zero_40[4];           // 0x40
    float height_map[2][4];        // 0x50: scene_env_height_map_params' two outputs (with the stage)
    float centre_x;                // 0x70
    float height;                  // 0x74
    float centre_z;                // 0x78
    uint32_t unk_7c;               // 0x7c: not written
};
static_assert(sizeof(SimCubo) == 0x80);

// ---- the integration (externs) --------------------------------------------------------------------------------------

/// The vfunc 0 casts' types: the type statics' addresses, compared by address in the casts (C: f_831da810 cmp x1,
/// [g_84ca9af0]): kEnvParam 0x84e41658 (g_84ca2d68: scene_env_param_parent_b and the walk at 0x8048e868, the env node's
/// type, f_831dbd10 "MultiLayeredMapHeight"), kStageParam 0x84df44c0 (g_84c9e838: f_80839480, scene_stage_param_parent_b
/// and the casts at 0x8048dc38 / 0x8048e080), kWaterSimParam 0x84e5e1b0 (g_84ca9af0: water_sim_param_parent and the eight
/// walks inlined here). Each static holds [g_84c9dbd8] + 0x10 (env, water sim) or [g_84c9e848] + 0x10 = &g_849a5bb0
/// (stage); the guard's first-time init has no effect on the result
enum class SimParamType : uint8_t { kEnvParam, kStageParam, kWaterSimParam };
/// [[object]+0] (object, &type static): the object as a node of the type, or null
const void* sim_param_cast(const void* object, SimParamType type);
/// f_8035a0f0 (manager, &name): the camera of that name (kNameMain: the image's "Main"), or null
const NamedCamera* camera_find_by_name(const void* manager, const char* name);
/// [[p]+0x80](p) for an IntParam whose getter is not one of the three defaults
int32_t int_param_value_call(uint64_t fn, const IntParam* p);
/// scene_env_height_map_params 0x8048ea60 (out0, out1, the env node, 0; s0 the height): writes out0[4], out1[4]
void sim_height_map_params(float* out0, float* out1, const EnvNode* env, uint64_t x3, float height);
/// [[filter]+0x20](filter, handle) bit 0 (the release queue accepts the handle)
bool sim_release_accepts(const void* filter, const StageHandle* handle);
/// [[node]+0x60](node): the name hash's seed
uint64_t sim_handle_hash_seed(const StageNode* node);
/// util_hash_murmur64a_cstr (string, seed)
uint64_t sim_hash_murmur64a_cstr(const char* string, uint64_t seed);
/// [[block]+0x28](block): the alignment
uint32_t sim_block_alignment(uint64_t fn, SimUniformBlock* block);
// (water_volume_list.h: libc_memcpy_to_guest, nvn_memory_pool_get_flags, nvn_memory_pool_flush_mapped_range)

/// The three IntParam getters scene_param_int_sum reads +0x24 for instead of calling (f_834afa20, f_834b03c0, f_834aff10)
inline constexpr uint64_t kIntParamDefaultGetters[3] = {0x834afa20u, 0x834b03c0u, 0x834aff10u};

// ---- the functions --------------------------------------------------------------------------------------------------

/// The parent functions f_80839480, scene_stage_param_parent_b 0x80839a90 (kStageParam), water_sim_param_parent
/// 0x831db490 (kWaterSimParam), scene_env_param_parent_b 0x82bf1860 (kEnvParam) (44 / 43 / 44 / 44 instructions; called
/// with node + 0x10): the parent when the node has a link, the link's block is set, its generation is the node's and
/// its object is set; then the object's cast; null otherwise. (C: the same logic in each; they differ in the type
/// static, the guard's init (0x80839a90 stores the literal &g_849a5bb0, the value the others compute) and the frame.)
const void* sim_param_parent(const ParamHeader* n, SimParamType type);

/// water_sim_param_normal_height 0x8048e940: &NormalHeight of the first node up the parents with its own byte
const float* water_sim_param_normal_height(const WaterSimParam* p);
/// scene_stage_param_word_2c4 0x8048e9a0, scene_stage_param_name 0x8048d940 (by f_80839a90)
const uint32_t* scene_stage_param_word_2c4(const StageNode* n);
const char* const* scene_stage_param_name(const StageNode* n);
/// scene_env_param_string_38 0x8048f3f0 (by f_82bf1860)
const char* const* scene_env_param_string_38(const EnvNode* n);
/// scene_param_int_sum 0x8048f450: the value (+0x24 or the getter's) plus the parent's sum
int32_t scene_param_int_sum(const IntParam* p);

/// water_surface_sim_update 0x8048d9a0 (sim x0, frame x1, view x2). `frame` is the stack frame sp+8 (the cUBO):
/// the words the code does not write keep the bytes passed in.
void water_surface_sim_update(WaterSurfaceSim* sim, const SimFrame* frame, const SimView* view,
                              const WaterSimGlobals& g, SimCubo& cubo);

}  // namespace hr::port::water
