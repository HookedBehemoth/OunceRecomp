// Verified against 0x80435bc0..0x80435de0 (with the stubs listed in shape_lookup.cpp) and 0x83be2200..0x83be286c by line on 2026-11-27: 0 deviations fixed
//   Comment corrected: the water models take tera_render_type too (below), not route_render_type.
// The Ground stage drawer's entry: its global gates and the shape lookup, 0x80435bc0..0x80435de0 (the head of the
// drawer function the labels call draw_deformable_model; the rest is terrain/ground_draw.{h,cpp}), and the TeraTerrain
// branch of the model option callback tera_model_option_callback f_83be2200 (0x83be2200..0x83be286c; the vtable
// 0x84c934a0 slot +0x10, called per shape and pass slot at shape_material_list_driver 0x804434c4).
//
// Program selection (C): the drawer binds no program. The shape's program comes from the generic material driver:
// the material's static key (from the bfres: Terrain.TeraTerrain's material, shape -> material by
// TeraShape::material_index) plus the dynamic key of the pass slot (gsys_assign_type) and of the option callback. For
// the model TeraTerrain the callback adds tera_render_type by the exact shape name (tera_render_type_option): the
// seams DegeneracyX / DegeneracyY get hiatus_x / hiatus_y, the Normal* shapes normal, the rest (the Deformable
// shapes, ZOnly) nothing, which is the default (normal). The seams use material OpaqueFar (C, Terrain.TeraTerrain.bfres:
// NormalNear -> OpaqueNear, NormalMiddle -> OpaqueMiddle, NormalFar / DegeneracyX / DegeneracyY -> OpaqueFar, the
// *Deformable shapes -> Opaque*Deformable, ZOnly / ZOnlyDeformable -> ZOnly / ZOnlyDeformable of terrain_zonly).
// terrain_ground's tera_render_type (C, TerrainGround.bfsha): dynamic key word 20, mask 0x06000000, choices normal 0,
// hiatus_y 1 (0x02000000), hiatus_x 2 (0x04000000); terrain_zonly's has the one choice normal (mask 0x04000000).
#pragma once

#include <cstdint>

namespace hr::port::terrain {

/// The drawer's material slots (U+0x1264 + 4k; filled by tera_drawer_material_slots f_80942d20 with the material
/// dictionary indices of these names, -1 when absent)
enum class TeraMaterialSlot : uint8_t {
    kOpaqueNear = 0,
    kOpaqueMiddle = 1,
    kOpaqueFar = 2,
    kZOnly = 3,
    kOpaqueNearDeformable = 4,
    kOpaqueMiddleDeformable = 5,
    kOpaqueFarDeformable = 6,
    kZOnlyDeformable = 7,
};

/// The drawer's unit U ([[S+0x78]], after its RTTI cast: vtable[0] == f_810ab060, else a call with g_84e97e70; the
/// cast is the caller's). Only the fields read here.
struct TeraDrawerUnit {
    uint8_t unk_0000[0x1264];
    int32_t material_slots[8];          // +0x1264 (TeraMaterialSlot order; the per-slot sampler indices follow at +0x1284)
};
static_assert(__builtin_offsetof(TeraDrawerUnit, material_slots) == 0x1264);

/// The tera view TV ([entry+8]); only the fields read
struct TeraDrawView {
    uint8_t unk_000[0xf0];
    int32_t stage_count;                // +0x0f0
    uint8_t unk_0f4[0x4];
    void* const* stages;                // +0x0f8 (each stage's +0x10 word is its type id)
    uint8_t unk_100[0x128 - 0x100];
    void* meshes[6];                    // +0x128 (TeraGridMesh*: the six patch meshes)
    uint8_t unk_158[0x5a0 - 0x158];
    uint16_t flags;                     // +0x5a0 (bit 10: no terrain draw)
};
static_assert(__builtin_offsetof(TeraDrawView, stages) == 0xf8);
static_assert(__builtin_offsetof(TeraDrawView, meshes) == 0x128);
static_assert(__builtin_offsetof(TeraDrawView, flags) == 0x5a0);

/// One view entry of the drawer (0xf8 bytes)
struct TeraDrawViewEntry {
    uint8_t unk_00[0x8];
    TeraDrawView* view;                 // +0x08
    uint8_t unk_10[0xf8 - 0x10];
};
static_assert(sizeof(TeraDrawViewEntry) == 0xf8);

/// The drawer S ([a0+0x18]); only the fields read here
struct TeraDrawer {
    uint8_t unk_0000[0x8];
    void* scene;                        // +0x0008 (null: no draw)
    uint8_t unk_0010[0x78 - 0x10];
    void** unit;                        // +0x0078 ([unit] = U before its cast)
    uint8_t unk_0080[0x1e28 - 0x80];
    uint32_t view_count;                // +0x1e28
    uint8_t unk_1e2c[0x4];
    TeraDrawViewEntry* views;           // +0x1e30 (an index >= the count reads entry 0)
};
static_assert(__builtin_offsetof(TeraDrawer, view_count) == 0x1e28);
static_assert(__builtin_offsetof(TeraDrawer, views) == 0x1e30);

/// The engine's graphics config ([G+0x68])
struct TeraGraphicsConfig {
    uint8_t unk_000[0x25c];
    uint8_t flags;                      // +0x25c (bit 0 clear: no draw)
};

/// The override object [G+0xa40]
struct TeraDrawOverride {
    uint8_t unk_00[0x10];
    uint8_t flags;                      // +0x10 (bit 0 set: no draw)
    uint8_t unk_11[0x58 - 0x11];
    uint32_t mode;                      // +0x58 (!= 0xfe: no draw)
};

/// The engine globals G = [g_84c9f1e8]; only the gate fields
struct TeraDrawGlobals {
    uint8_t unk_000[0x68];
    const TeraGraphicsConfig* config;   // +0x068
    uint8_t unk_070[0x90 - 0x70];
    uint8_t busy;                       // +0x090 (!= 0: no draw)
    uint8_t unk_091[0xa40 - 0x91];
    const TeraDrawOverride* override_;  // +0xa40 (null: no gate)
    uint8_t unk_a48[0xaa8 - 0xa48];
    uint32_t flags;                     // +0xaa8 (bits 2 and 3 both required)
};
static_assert(__builtin_offsetof(TeraDrawGlobals, busy) == 0x90);
static_assert(__builtin_offsetof(TeraDrawGlobals, override_) == 0xa40);
static_assert(__builtin_offsetof(TeraDrawGlobals, flags) == 0xaa8);

/// The shape unit (draw args +8); only the fields read
struct TeraShapeUnit {
    uint8_t unk_00[0x1a];
    uint16_t material_index;            // +0x1a (the bfres material index)
    uint8_t unk_1c[0x68 - 0x1c];
    const void* const* res;             // +0x68: [[res+8]+8] the name (a bfres string: u16 length, then the chars)
};
static_assert(__builtin_offsetof(TeraShapeUnit, res) == 0x68);

/// The draw context (draw args +0); only the pass byte
struct TeraDrawContext {
    uint8_t unk_00[0x39];
    uint8_t pass;                       // +0x39 (TerrainPass)
};

/// The stage type id the lookup searches the view's stages for (the Ground stage)
constexpr uint32_t kTeraGroundStageType = 0x24950135;

/// What the lookup hands the rest of the drawer
struct TeraShapeLookup {
    TeraDrawView* view;                 // x22's entry's view
    void* meshes[6];                    // copied to x29-0x48 (pass 7: the alternate meshes)
    void* stage;                        // the first stage of type kTeraGroundStageType, before its cast (null: none)
    TeraMaterialSlot material;          // w4
    const char* name;                   // the shape's name as tera_shape_parse takes it (the u16 length first)
    uint8_t pass;                       // w28
};

/// The lookup: false when a gate fails or the shape's material is none of U's eight slots (the drawer returns).
/// alt_meshes = [g_84ca7c50]+0x1b0 (six pointers; read only in pass 7). unit must be non-null (the engine faults).
bool tera_shape_lookup(const TeraDrawer& s, const TeraDrawerUnit& unit, uint32_t view_index,
                       const TeraDrawContext& ctx, const TeraShapeUnit& shape, const TeraDrawGlobals& g,
                       void* const* alt_meshes, TeraShapeLookup* out);

/// tera_render_type values (the option callback's obj+0x10 bit; the dynamic key word 20 bits 25..26 of
/// terrain_ground: normal 0, hiatus_y 0x02000000, hiatus_x 0x04000000)
enum class TeraRenderType : uint8_t {
    kNone = 0,                          // no option added (the program's default: normal)
    kNormal,                            // "tera_render_normal"
    kHiatusX,                           // "tera_render_hiatus_x"
    kHiatusY,                           // "tera_render_hiatus_y"
};

/// The TeraTerrain branch of f_83be2200: model "TeraTerrain" and the exact shape name (chars, without the length)
/// give the tera_render_type option; *bit gets the callback's obj+0x10 bit (NormalNear 1, NormalMiddle 2, NormalFar 4,
/// DegeneracyX 8, DegeneracyY 0x10). Not ported, kNone here: the models TeraWater and TeraWaterQuickSand (the same five
/// shape names and tera_render_type values, bits 0x20, 0x40, 0x80, 0x100, 0x200) and TeraRoute (route_render_type:
/// Dependence route_render_normal 0x400, Independence route_render_edge 0x800, DependenceDegeneracy
/// route_render_hiatus_normal 0x1000, IndependenceDegeneracy route_render_hiatus_edge 0x2000). Both names are read
/// as bfres strings from the chars on (+2): the model's [[[x1+8]+0x10]+8], the shape's [[[x1+0x18]+8]+8]; the option
/// goes to the list [x1] (name at +0x10 + 16n, value at +0x210 + 16n, count at +8, no bound check).
TeraRenderType tera_render_type_option(const char* model_name, const char* shape_name, uint32_t* bit);

/// The option's value string ("tera_render_normal", ...; null for kNone)
const char* tera_render_type_value(TeraRenderType t);

}  // namespace hr::port::terrain
