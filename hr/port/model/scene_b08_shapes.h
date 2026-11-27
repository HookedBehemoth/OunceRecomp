// Verified against 0x8051a860 .. 0x8051a994 by line on 2026-11-27: 0 deviations fixed (on the literal form,
// hr/port/scene_b08_shapes_add.{h,cpp}; this file is its readability pass, object code identical:
// work/handover/tools/port_neutral.py)
// Span 0x8051a860..0x8051a994 (model_scene_b08_shapes_add, 78 instructions). Unit (I): the model manager's shadow
// lists, with model_mgr_shadow_lists_submit 0x8051a9a0 (its out-of-line twin of cull_cpu_shapes' region F, which
// calls this) and model_scene_b90_update 0x8051b050 / cull_occluder_aabb_test 0x8051b130 next to it.
//
// A model's shapes into the list of the scene object [scene+0xb08]. Callers: cull_cpu_shapes (0x8009bb80) at
// 0x800a3114, region F (render/cull_cpu_shapes.cpp), when [scene+0xb08] is set and the model resource's
// pass_flags_any has kMaterialSceneList; model_mgr_shadow_lists_submit 0x8051a9a0; 1 more bl (not read).
//
// Fields read (owner): the list object (game logic, U: what it is); the model, its shapes and materials (port).
// Hand code (hr/, read only): no list of kMaterialSceneList shapes (U: which pass draws [scene+0xb08]'s list).
#pragma once

#include <cstdint>

#include "port/model/unit_draw.h"

namespace hr::port::model {

/// MaterialSetEntry::pass_flags bit of the shapes that go into [scene+0xb08]'s list
constexpr int kMaterialSceneListBit = 5;

/// [model+0x40] (port; meaning unknown beyond the LOD nibble)
struct ModelUnk40 {
    uint8_t lod = 0;   // +0x64: bits 0..3: the LOD nibble (render::RecordState bits 6..9) of the light lists' and
                       // [scene+0xb08]'s records
};

/// [scene+0xb08] (game logic; what it is is unknown)
struct SceneB08List {
    uint32_t record_counter = 0;        // +0x08 (ldadd in the engine; no limit but the pool's capacity)
    RecordPool* record_pool = nullptr;  // +0x10
    RecordList* list = nullptr;         // +0x18
};

// ---- the rest of cull_cpu_shapes' region F inputs -------------------------------------------------------------------
// The types model/unit_draw.h leaves incomplete, completed here (the layout is hr/port/ccs_model80_types.h's), and
// the scene and globals region F (render/cull_cpu_shapes.cpp) reads.


/// MaterialSetEntry::pass_flags bits region F tests (kMaterialSceneListBit: model/scene_b08_shapes.h)
namespace MaterialPass {
constexpr int kLocalLightCasterBit = 1;    // a local light's caster (the light lists)
constexpr int kDepthShadowCasterBit = 2;   // a local depth shadow caster (model_lds_casters_add_a / _b with bit 2)
constexpr int kSceneC18ListBit = 3;        // [scene+0xc18]'s list (every shape of the model)
constexpr uint32_t kSceneB90Update = 1u << 0;   // ModelResource::pass_flags_any bit 0: model_scene_b90_update runs
}  // namespace MaterialPass

/// LocalDepthShadow::enabled bit 0: the shadow takes casters
constexpr uint8_t kDepthShadowEnabled = 1u << 0;

/// LocalLight::flags bits (the light's state word +0x5f8)
namespace LocalLightFlag {
constexpr int kActiveBit = 1;         // read: must be set
constexpr int kHasCastersBit = 2;     // written: set when a shape went into the light's list (cleared elsewhere, U)
constexpr uint32_t kHasCasters = 1u << kHasCastersBit;
constexpr int kSkipBit = 4;           // read: must be clear (meaning unknown)
constexpr uint32_t kPositiveSign = 1u << 5;   // written: ModelShadowParams::sign_value > 0
constexpr uint32_t kNegativeSign = 1u << 6;   // written: ModelShadowParams::sign_value < 0
constexpr int kSkip9Bit = 9;          // read: must be clear (meaning unknown)
}  // namespace LocalLightFlag

/// A local light (game logic)
struct LocalLight {
    uint32_t flags = 0;          // +0x5f8: see LocalLightFlag
    float box_min[3] = {};       // +0x680: the light's world AABB
    float box_max[3] = {};       // +0x68c
    float unk_7c0 = 0;           // +0x7c0: must be != 0 (I: the intensity)
    float unk_7c8 = 0;           // +0x7c8: must be != 0 (meaning unknown)
};

/// A light slot of the local depth shadow (0x20 bytes)
struct LdsLightSlot {
    LocalLight* light = nullptr;   // +0x10
};

/// A light list of the local depth shadow
struct LdsLightList {
    RecordList* list = nullptr;    // +0x08
};

/// The local depth shadow's camera (game logic)
struct LdsCamera {
    float side_planes[4][4] = {};  // +0x1f0..+0x22f: (nx, ny, nz, d); a box is out when n·p + d > 0 for its nearest corner
    float extra_planes[2][4] = {}; // +0x230..+0x24f: two more planes
    float box_min[3] = {};         // +0x250: the camera's AABB
    float box_max[3] = {};         // +0x25c
};

/// ModelShadowParams::flags bits (the code tests the top byte, +0x8b, as flags >> kByte3Shift & bit)
namespace ModelShadowFlag {
constexpr int kSignToLightBit = 16;    // byte +0x8a bit 0: the sign of sign_value goes into the light's flags
constexpr int kByte3Shift = 24;
constexpr uint32_t kSecondShadow = 8;  // byte +0x8b bit 3: the second local depth shadow [scene+0xcc0]
constexpr uint32_t kSkipCasters = 0x40;   // byte +0x8b bit 6: skip the casters' lists
constexpr uint32_t kCastersB = 1;      // ModelShadowParams::casters_b bit 0: model_lds_casters_add_b's list
}  // namespace ModelShadowFlag

/// [[model+0x78]+0x18] (port / game logic)
struct ModelShadowParams {
    int32_t light_index = -1;    // +0x28: the local light (-1: none) (U: writer)
    float sign_value = 0;        // +0x2c: model_scene_b90_update writes it
    uint32_t c18_sub_index = 0;  // +0x30: [scene+0xc18]'s records' sub-index
    uint32_t flags = 0;          // +0x88: see ModelShadowFlag (model_scene_b90_update reads bits 6, 15, 16)
    uint32_t casters_b = 0;      // +0x8c: bit 0: model_lds_casters_add_b's list
};

/// [model+0x78]
struct ModelUnk78 {
    ModelShadowParams* params = nullptr;   // +0x18
};

/// [model+0x80], the model's shadow-lists object
struct ModelUnk80 {
    uint64_t submit = 0;   // [[obj]+0x10]: the guest address of its vfunc +0x10 (model_mgr_shadow_lists_submit 0x8051a9a0)
};

/// [scene+0xc18] (game logic)
struct SceneC18List {
    uint32_t record_counter = 0;        // +0x4c
    RecordPool* record_pool = nullptr;  // +0x50
    RecordList* list = nullptr;         // +0x58
};

/// The scene ([[g_84c9e740]+0x1e8]) as region F reads it (game logic)
struct ShadowScene {
    SceneB08List* b08_list = nullptr;                 // +0xb08
    void* b90_object = nullptr;                       // +0xb90: model_scene_b90_update's (U: f[+0xc], f[+0x10] read)
    LocalDepthShadow* depth_shadow = nullptr;         // +0xba8 (ModelShadowFlag::kSecondShadow clear)
    SceneC18List* c18_list = nullptr;                 // +0xc18
    LocalDepthShadow* second_depth_shadow = nullptr;  // +0xcc0 (kSecondShadow set)
};

/// Region F's globals
struct ShadowListsEnv {
    ShadowScene* scene = nullptr;            // [[g_84c9e740]+0x1e8]
    uint64_t default_submit = 0x8051a9a0;    // g_84ca9eb0: the image's ModelUnk80 vfunc +0x10
    uint64_t default_shape_get = 0x80517340; // g_84ca3100: the image's shape getter (model_shape_item_get)
    const int32_t* light_divisors = nullptr; // g_83ca34e0: indexed by LocalDepthShadow::unk_c60 (meaning unknown)
};

/// model_scene_b08_shapes_add 0x8051a860 (o, model): each shape whose material has kMaterialSceneListBit takes a
/// record from the list object's pool, its state the material's class, the shape's group bit and the model's LOD
/// nibble, and is appended to the list. The shapes come through the model's shape getter (always a virtual call).
/// Result: 1 when a shape went, else 0.
uint32_t model_scene_b08_shapes_add(SceneB08List& o, const ShadowModel& model);

}  // namespace hr::port::model
