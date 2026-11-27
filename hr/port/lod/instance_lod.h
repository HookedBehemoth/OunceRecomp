// Verified against 0x836b82e0 .. 0x836b8c2c by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/instance_lod.cpp; this file is its readability pass, object code identical: work/handover/tools/port_neutral.py)
//
// Translation unit: 0x836b82e0..0x836b8c2c, one function with no port-relevant neighbour (the next ported function,
// cull_visible_list_add 0x8366d170, lies 590 functions away). Likely original unit (I): the engine's LOD calculator
// class of the cull subsystem (the function reads the scene's ModelLodParam and the model's LOD table).
//
// The instance LOD choice: which level of detail an instance of a model draws at in one view.
//
// The engine function is cull_instance_lod_choose 0x836b82e0 (595 instructions). The per-view instance culls call it
// for every instance that survived the view tests (190 call sites, all template instances of the per-view cull;
// cull_instances_view 0x8363c470 calls it at 0x8363c814). The cull fills the instance's view record and a LodQuery
// on its stack; this function writes the record's LOD. docs/graphics/foliage.md "Recipe: the spruce trees' crowns"
// describes the same rule in prose.
#pragma once

#include <cstdint>

#include "port/cull/types.h"
#include "port/param/param_node.h"

namespace hr::port::lod {

using cull::CameraRecord;
using param::ParamNode;
using param::ParamTypeId;
using cull::Instance;
using cull::InstanceViewRecord;
namespace ViewMask = cull::ViewMask;
namespace ViewRecordFlag = cull::ViewRecordFlag;

// ---- the LOD owner: the scene's LOD settings ([model+0x88]) --------------------------------------------------------

/// The owner's vtable. The LOD choice runs its own rule only when both slots are the scene's; any other owner's
/// virtual function returns the LOD instead.
struct LodOwnerVtable {
    uint64_t vfunc0 = 0;   // +0x00: guest code address (the scene's: 0x831f48b0)
    uint64_t vfunc1 = 0;   // +0x08: guest code address (the scene's: 0x831f4d80)
};

/// The scene's parameter objects ([S+0xd50])
struct SceneParams {
    const ParamNode* model_lod_param = nullptr;   // +0x150: the ModelLodParam node (StaticOffset, FovyScale, ...)
};

/// S = [model+0x88]: the scene, as far as the LOD choice reads it. Game logic: the scene's update writes these
/// values; the writers of most are unknown.
struct SceneLodSettings {
    const LodOwnerVtable* vtable = nullptr;   // +0x000
    const SceneParams* params = nullptr;      // +0xd50
    float distance_offset = 0;                // +0xd84: added to the distance limit when the fovy rule runs
    float fovy = 0;                           // +0xd88: the camera fovy the fovy rule divides by; 0 turns it off
    float distance_limit = 0;                 // +0xd8c: L, beyond it the distance rule keeps the start LOD
    float start_scale = 0;                    // +0xd90: scales the model's start coefficient
    uint64_t render_flags = 0;                // +0xe20: see SceneLodFlag::kScreenSizeRule
    uint32_t lod_flags = 0;                   // +0xe30: see SceneLodFlag::kKeepStartLod
    uint8_t forced_max_kinds = 0;             // +0xe36: bits 4..7 force LOD n for model kinds 3, 0, 1, 2
    float screen_height = 0;                  // +0x1510: H of the screen-size rule
    float screen_scale = 0;                   // +0x1514
    float kind_size_factor[4] = {};           // +0x1518: K per model kind (kind < 4)
};

namespace SceneLodFlag {
constexpr uint64_t kScreenSizeRule = 1ull << 22;   // render_flags: use the screen-size rule
constexpr uint32_t kKeepStartLod = 1u << 3;        // lod_flags: never raise the start LOD
// forced_max_kinds: LOD n for the model kind (bit 4 also skips the distance rule). The bit indices are named too,
// since the code extracts the bit (ubfx) and the shift form keeps the literal port's object code.
constexpr int kForceKind3Bit = 4;
constexpr int kForceKind0Bit = 5;
constexpr int kForceKind1Bit = 6;
constexpr int kForceKind2Bit = 7;
constexpr uint8_t kForceKind3 = 1u << kForceKind3Bit;
constexpr uint8_t kForceKind0 = 1u << kForceKind0Bit;
constexpr uint8_t kForceKind1 = 1u << kForceKind1Bit;
constexpr uint8_t kForceKind2 = 1u << kForceKind2Bit;
}  // namespace SceneLodFlag

// ---- the model unit's LOD parameters ([[U+0x78]+0x18]) -------------------------------------------------------------

/// The model's own LOD parameters. Owner: model_instance_setup from the unit's files (the placement and the bfres
/// user data); docs/graphics/foliage.md.
struct ModelLodParams {
    int32_t raised_start_lod = 0;         // +0x38: the start LOD when raise_start == 1
    uint8_t raise_start = 0;              // +0x3c
    float start_coefficient = 0;          // +0x40: the distance rule's start, times SceneLodSettings::start_scale
    float max_level_scale = 0;            // +0x44: times MaxLevelDistScale, the distance one LOD step spans
    float max_deviation[15] = {};         // +0x48: per LOD, the screen-size rule's allowed deviation (k < kMaxDeviationLods)
    uint8_t forced_lod = 0xff;            // +0x84: read signed; kNoForcedLod, else the forced LOD
    uint8_t kind = 0;                     // +0x87: the model kind, see ModelLodKind
    uint32_t flags = 0;                   // +0x88: see ModelLodFlag
};

constexpr uint32_t kMaxDeviationLods = 15;   // ModelLodParams::max_deviation's entries; LODs past it read entry 0
constexpr int32_t kNoForcedLod = -1;   // ModelLodParams::forced_lod read signed: no forced LOD

/// Values of ModelLodParams::kind (+0x87). The kind selects SceneLodSettings::kind_size_factor and the scene's
/// forced_max_kinds bit; kind 3 also skips the screen-size rule. What the kinds stand for is not known (rule C).
namespace ModelLodKind {
constexpr uint8_t k0 = 0;
constexpr uint8_t k1 = 1;
constexpr uint8_t k2 = 2;
constexpr uint8_t k3 = 3;
constexpr uint32_t kCount = 4;   // kinds below this index kind_size_factor; others use entry 0
}  // namespace ModelLodKind

namespace ModelLodFlag {
constexpr int kCubeMapLodBit = 22;
constexpr uint32_t kCubeMapLod = 1u << kCubeMapLodBit;        // one LOD fewer (b+0x8a bit 6)
constexpr uint32_t kHandheld1080 = 1u << 23;      // lod_ignore_low_resolutions_for_handheld: H = 1080 (b+0x8a bit 7)
constexpr uint32_t kFovyRule = 1u << 24;          // the distance limit follows the fovy timeline (b+0x8b bit 0)
}  // namespace ModelLodFlag

/// [U+0x78], the model unit's parameter holder (only the LOD parameters are read here)
struct ModelUnitParams {
    const ModelLodParams* lod = nullptr;          // +0x18
};

/// U, the model unit
struct ModelUnit {
    const ModelUnitParams* params = nullptr;      // +0x78
};

// ---- the instance's resource readiness ([[I+0x18]+0x68]) -----------------------------------------------------------
// Game logic: the resource loader. The LOD choice reads the model unit through these only when the resource and all
// its flagged dependencies are loaded. What most of these fields mean is not known; they are named by offset and
// tested as the code tests them.

/// Values of ResourceLoadState::state (+0x10). Only these three are tested; the names say what the readiness test
/// does with them, the loader's own meaning is not known (rule C).
enum class ResourceState : uint32_t {
    kBusy = 7,       // off the loader threads: not ready
    kHasData = 8,    // ready if unk_30 is set and no pending bit
    kComplete = 0xe, // ready
};

/// Values of ResourceLoadState::stage (+0xdb) and ::unk_163 the test distinguishes (meaning unknown, rule C):
/// below kFirstBusy passes, kSettled passes after a barrier, anything else is not ready.
namespace ResourceStage {
constexpr uint8_t kOne = 1;         // passes without the further checks off the loader threads
constexpr uint8_t kFirstBusy = 2;   // stages >= this are busy, except kSettled
constexpr uint8_t kSettled = 6;
}  // namespace ResourceStage

/// Bits of ResourceLoadState::unk_04 and ::unk_0e (meaning unknown, rule C)
namespace ResourceStateBit {
constexpr uint8_t kAltStage = 1u << 7;   // unk_04, read as the sign bit: check unk_163 instead of state
constexpr uint8_t kPending = 1u << 4;    // unk_04: with kCheckPending, not ready
constexpr uint8_t kCheckPending = 1u << 7;   // unk_0e
}  // namespace ResourceStateBit

/// A resource's load state
struct ResourceLoadState {
    uint8_t unk_04 = 0;                         // +0x04: see ResourceStateBit
    uint8_t unk_0e = 0;                         // +0x0e: see ResourceStateBit
    ResourceState state = ResourceState{};      // +0x10
    uint64_t unk_30 = 0;                        // +0x30: must be set for ResourceState::kHasData
    uint8_t stage = 0;                          // +0xdb: see ResourceStage
    uint8_t unk_163 = 0;                        // +0x163: the stage tested with ResourceStateBit::kAltStage
};

/// Bits of ResourceDependency::flags and ResourceHandle::flags
namespace ResourceFlag {
constexpr uint8_t kTested = 1u << 1;     // the readiness test applies to this entry
constexpr uint8_t kHasState = 1u << 3;   // the entry has a load state
}  // namespace ResourceFlag

/// One dependency of a resource handle
struct ResourceDependency {
    uint8_t flags = 0;                          // +0x00: see ResourceFlag
    const ResourceLoadState* state = nullptr;   // +0x08
    uint32_t unk_10 = 0;                        // +0x10: == 1 (with unk_18 != 0) fails the test (meaning unknown)
    uint64_t unk_18 = 0;                        // +0x18
};
constexpr int64_t kResourceDependencyStride = 0x28;   // the engine's dependency size (the walk counts bytes)

/// The model resource handle
struct ResourceHandle {
    const ModelUnit* unit = nullptr;                    // +0x00
    uint8_t flags = 0;                                  // +0x08: see ResourceFlag
    const ResourceLoadState* state = nullptr;           // +0x10
    uint32_t unk_18 = 0;                                // +0x18: == 1 (with unk_20 != 0) fails the test
    uint64_t unk_20 = 0;                                // +0x20
    int32_t dependency_count = 0;                       // +0x30 (ldrsw)
    const ResourceDependency* dependencies = nullptr;   // +0x38
};

/// [[slot+0]], the slot's owner
struct ResourceOwner {
    const uint8_t* loaded = nullptr;    // +0xa0: b[...] != 0 when loaded
};

/// The instance's resource slot
struct ResourceSlot {
    const ResourceOwner* owner = nullptr;   // +0x00
    const ResourceHandle* handle = nullptr; // +0x08
    uint32_t status = 0;                    // +0x3c (ldapr): see kResourceSlotReady
};
constexpr uint32_t kResourceSlotReady = 1u << 16;   // ResourceSlot::status: the slot's unit may be read

}  // namespace hr::port::lod

namespace hr::port::cull {
/// [I+0x18], the instance's resource
struct InstanceResource {
    const lod::ResourceSlot* slot = nullptr;   // +0x68
};
}  // namespace hr::port::cull

namespace hr::port::lod {

// ---- the query the cull builds (cull_instances_view's stack, sp+0x58) ----------------------------------------------

/// What the cull passes to the LOD choice for one instance and view. Built by the cull from the model and the view
/// (hr/port/cull_instances_view.cpp builds it the way cull_instances_view does).
struct LodQuery {
    const uint8_t* lod_table = nullptr;          // +0x00: T = [model+0x40] + 0x100·view (see lod_table_* below)
    const CameraRecord* camera = nullptr;        // +0x08
    const float* sphere = nullptr;               // +0x10: the sphere the record was tested with (x, y, z, r)
    const SceneLodSettings* owner = nullptr;     // +0x18: [model+0x88]; null runs the owner-less rule
    uint32_t view_index = 0;                     // +0x20: h[V+0]
    uint32_t occluder_bits = 0;                  // +0x24: the occluder test's bits, see kOccluderTestBits
    int32_t min_lod = 0;                         // +0x28: b[ctx+0x2c]
    int32_t lod_count = 0;                       // +0x2c: n
    float view_depth_limit = 0;                  // +0x30: f[V+8], the owner-less rule's depth limit (-1000 by default)
    const void* subject = nullptr;               // +0x38: the Instance (subject_is_instance) or the ModelUnit
    uint32_t subject_is_instance = 0;            // +0x40
};

/// LodQuery::occluder_bits: bits 1..2 come from the occluder test (their meaning is not known, rule C); with either
/// set, the instance counts as in the cascades only if its record has ViewMask::kCascade0.
constexpr uint32_t kOccluderTestBits = 0x6;

/// The model's per-view LOD table T (0x100 bytes). Writer: model_lod_table_write 0x80516d50 / f_80516f10.
constexpr uint32_t kLodTableDistance = 0x00;     // f: D, the distance the rules start from
constexpr uint32_t kLodTableStepScale = 0x08;    // f: E, scales the distance into LOD steps
constexpr uint32_t kLodTableSizeThresholds = 0x08;   // f[k] at +0x08 + 4k: the dead size-table rule's thresholds
constexpr uint32_t kLodTableCascadeCut = 0x4c;   // b: from this LOD on, the instance drops its cascade bits

/// The globals the LOD choice reads (system / game logic)
struct LodGlobals {
    uint8_t ownerless_distance_rule = 1;   // b[g_84ea2cd0]: gfx_system_init sets 1, so the size-table rule is dead
    uint64_t scene_vfunc0 = 0;             // g_84caa3e0: the scene's vfunc 0 (0x831f48b0)
    uint64_t scene_vfunc1 = 0;             // g_84caa3e8: the scene's vfunc 1 (0x831f4d80)
    uint64_t loader_tls_low = 0;           // [[g_84ca34c0]+0x98]: the loader threads' TLS value range
    uint64_t loader_tls_high = 0;          // [[g_84ca34c0]+0xa0]
    uint32_t tls_slot = 0;                 // [[g_84cb4890]+0x48]
    ParamTypeId param_type;                // g_84ca99b8, for the parameter node walk
};

// ---- engine functions the integration provides ---------------------------------------------------------------------

/// nn::os::GetTlsValue (os_get_tls_value 0x851095f0): the calling thread's value in the slot. The readiness test
/// compares it with the loader threads' range.
uint64_t os_get_tls_value(uint32_t slot);

/// A non-scene owner's LOD function: the guest function at fn, called as fn(owner, rec, query), returns the LOD.
int32_t call_owner_lod_function(uint64_t fn, const SceneLodSettings* owner, InstanceViewRecord* rec,
                                const LodQuery* query);

// ---- the function -------------------------------------------------------------------------------------------------

/// Chooses the instance's LOD for one view and stores it in rec.lod.
///
/// A record that keeps its LOD (ViewRecordFlag::kKeepLod) or carries a forced one is done first. Without an owner, a distance
/// ramp over the view depth picks the LOD. With the scene as owner, the scene's rule runs: after the readiness and
/// forcing gates, the screen-size rule (each LOD's allowed deviation against the projected size) or the distance
/// rule (a ramp from the table's start distance to the scene's limit, the fovy timeline optionally moving the limit,
/// then a remap for models with 6 LODs or more). The result never drops below the query's minimum. Finally, an LOD
/// at or past the table's cascade cut clears the record's cascade bits, so far instances cast no sun shadow.
void choose_instance_lod(InstanceViewRecord& rec, const LodQuery& query, const LodGlobals& g);

}  // namespace hr::port::lod
