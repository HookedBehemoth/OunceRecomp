// The plain-struct inputs of cull_cpu_shapes 0x8009bb80 and its leaves (render/cull_cpu_shapes.h), by region. Each
// struct mirrors the fields one region reads of one engine object; a field's engine offset is in its trailing
// comment. Several regions read the same engine object (the model, the shape item, the view) through different
// structs: each keeps the layout its port was verified with, so they are not merged. The ports never read engine
// memory; pointers between the structs stand for the engine's pointers.
//
// Verified layout (offsets against the readers' asm, 2026-11-27): see the "Verified against" lines of
// render/cull_cpu_shapes.h, cull/cube_record.h, model/lds_casters_b.h and model/scene_b08_shapes.h. Owners: "game
// logic" (written by the game's update, comes from a capture), "file" (a file's value), "port" (written by another
// port), "system" (code addresses and system state), "unknown" (writer not found).
//
// The engine's atomics (ldadd / ldset / ldclr) are plain read-modify-writes here: the ports run on one thread (I: the
// engine runs cull_cpu_shapes on several cores at once, so the order of records between models is the cores' order).
#pragma once

#include <cstdint>

#include "port/cull/camera_aabb.h"
#include "port/cull/cascade_box.h"
#include "port/cull/frustum_aabb.h"
#include "port/cull/occluder_sphere.h"
#include "port/cull/types.h"
#include "port/model/scene_b08_shapes.h"

namespace hr::port::render {

// =====================================================================================================================
// The shape entries' world spheres and boxes (region A and its leaves shape_sphere_world_update, shape_sphere_merge,
// submesh_boxes_world_update)
// =====================================================================================================================

/// A shape's world sphere record (0x20 bytes). The centre's w lane is the matrix's w row times the local centre (1 for
/// an affine matrix).
struct ShapeSphere {
    float center[4] = {};        // +0x00
    float radius = 0;            // +0x10
    uint32_t unk_14[3] = {};     // +0x14..+0x1f: only copied, never computed (the 32-byte copies)
};

/// One LOD of a shape resource (res+0x18 + 0x38·k), the field the box update reads
struct ShapeLodBoxes {
    uint16_t box_count = 0;      // +0x34: the LOD's submesh box count
};

/// One source box of a shape resource (res+0x38 + 0x18·k)
struct ShapeLocalBox {
    float center[3] = {};        // +0x00
    float half_extent[3] = {};   // +0x0c
};

/// The node of the linked-shape list [[res+0x48]+0x640] (cull_cpu_shapes 0x8009d528)
struct ShapeLinkTarget {
    uint16_t shape_index = 0;    // +0x50: the linked shape's index into Model::shape_entries / ::shape_defs
};
struct ShapeLink {
    const ShapeLinkTarget* target = nullptr;   // +0x00
    const ShapeLink* next = nullptr;           // +0x08
};
struct ShapeResourceLinks {
    const ShapeLink* first = nullptr;          // +0x640
};

/// The shape resource [entry+0] (file: the FSHP and what the loader derives from it)
struct ShapeWorldResource {
    const ShapeLodBoxes* lods = nullptr;         // +0x18: lod_count records
    const uint16_t* sphere_matrices = nullptr;   // +0x20: the matrix index of each local sphere (skinned)
    const ShapeLocalBox* local_boxes = nullptr;  // +0x38
    const float* local_spheres = nullptr;        // +0x40: (x, y, z, r) each
    const ShapeResourceLinks* links = nullptr;   // +0x48
    uint16_t rigid_matrix = 0;                   // +0x54: the rigid shape's matrix index
    uint16_t sphere_count = 0;                   // +0x58: the local sphere count (skinned path)
    uint8_t skinned = 0;                         // +0x5a: != 0: skinned
    uint8_t lod_count = 0;                       // +0x5b
};

/// The model's matrix buffer [model+0xf8] (game logic: the bones' world matrices)
struct MatrixBuffer {
    const float* matrices = nullptr;   // +0x20: 16 floats a matrix, column j at +0x10·j
};

/// A submesh box in world space (0x20 bytes)
struct WorldBox {
    float min[4] = {};   // +0x00
    float max[4] = {};   // +0x10
};

/// A shape entry [model+0x100] + 0x70·k (port / game logic: the model's instantiation)
struct ShapeWorldEntry {
    const ShapeWorldResource* resource = nullptr;   // +0x00
    ShapeSphere* world_sphere = nullptr;            // +0x38: the world sphere record (null: not updated)
    WorldBox* world_boxes = nullptr;                // +0x40: the world submesh boxes, all LODs in LOD order
};

// =====================================================================================================================
// Region A: the entry (the event, the pass bits, the animation step, the shape spheres, the instance set)
// =====================================================================================================================

struct Model;
struct InstanceSet;

/// What an event record reports (EventRecord::kind)
enum class EventKind : uint32_t {
    kModel = 0,      // the model's event (ModelState::kEvent)
    kInstance = 1,   // an instance's (SetInstanceFlag::kEvent)
};

/// The event record the code builds at sp+0x188 (0x8009cb74.., 0x8009c684..) and passes to the event sink
struct EventRecord {
    EventKind kind = EventKind::kModel;   // +0x00
    const void* model = nullptr;          // +0x08: the model (kModel) or the instance set's model (kInstance)
    const void* instance = nullptr;       // +0x10: 0, or the instance
    uint64_t unk_18 = 0;                  // +0x18: 0
    int32_t unk_20 = -1;                  // +0x20: -1
    uint32_t unk_24 = 0;                  // +0x24: not written (the frame's earlier contents)
    uint64_t unk_28 = 0, unk_30 = 0, unk_38 = 0, unk_40 = 0;   // +0x28..+0x47: 0
};

/// [model+0]: the model's vtable slots the entry reads (guest code addresses)
struct ModelVtable {
    uint64_t cast = 0;                   // +0x000: the type cast (instance set model only); inline when the default
    uint64_t instance_set_scale = 0;     // +0x068: the instance set's row scale (instance set model only)
    uint64_t shape_def_get = 0;          // +0x1f0: the shape def of a shape list entry
    uint64_t anim_step = 0;              // +0x2a0: the animation step
    uint64_t shape_spheres_update = 0;   // +0x2e8: the shape spheres (default model_shape_spheres_update 0x835b97a0)
};

/// The vtable of the event sink at model+0x90
struct EventSinkVtable {
    uint64_t invoke = 0;          // +0x00: invoke(sink, record)
    uint64_t has_listeners = 0;   // +0x10: has listeners(sink), bit 0
};

/// The pass bits' per-view cache entries: 0x78 bytes each, the byte +0x74 bit 0 asks for their rebuild
constexpr uint64_t kViewCacheSize = 0x78;
constexpr uint64_t kViewCacheFlagsOffset = 0x74;
namespace ViewCacheFlag {
constexpr uint8_t kRebuild = 1u << 0;
}  // namespace ViewCacheFlag

/// Bits of ShapePassBits::flags (+0x21)
namespace ShapePassFlag {
constexpr uint8_t kRebuild = 1u << 0;   // rebuild the pass bits (model_shape_pass_bits_build)
}  // namespace ShapePassFlag

/// Bits of ShapePassBits::view_flags (+0x2c)
namespace ShapePassViewFlag {
constexpr int kFirstViewSelectBit = 5;   // with CullFlag::kViewTests: the first view's cull::ViewFlag::kCascadeIndexBit
                                         // selects index bit 3 (cull::ViewCullBit::kCascadesBit)
}  // namespace ShapePassViewFlag

/// [model+0x38]: the model's shape pass bits (port: model_shape_pass_bits_build; the same object as
/// ShapeListResource, cull::CubeModelParams and cull::ModelCullParams)
struct ShapePassBits {
    uint8_t* view_caches = nullptr;   // +0x00: view_cache_count entries of kViewCacheSize bytes
    uint32_t queues_used = 0;         // +0x18: zeroed here, the shape lists' queue bits
    uint8_t view_cache_count = 0;     // +0x20
    uint8_t flags = 0;                // +0x21: see ShapePassFlag
    uint32_t view_flags = 0;          // +0x2c: see ShapePassViewFlag
};

/// [model+0x158][k]: the shape def (the shape item; ShapeListItem is the same object)
struct ShapeDef {
    uint16_t entry_index = 0;   // +0x18: the index into Model::shape_entries
    uint32_t flags = 0;         // +0x54: see ShapeItemFlag
};

/// Bits of ShapeDef::flags and ShapeListItem::flags (+0x54)
namespace ShapeItemFlag {
constexpr uint32_t kSubmeshRuns = 0x3;                 // bits 0 and 1 both: build the submesh runs
constexpr uint32_t kSlotAlloc = 1u << 3;               // cull_geometry_slot_alloc after the LOD test
constexpr uint32_t kWorldBoxes = (1u << 0) | (1u << 6);   // either: update the world submesh boxes (meaning unknown)
constexpr uint32_t kOccluderTest = 1u << 7;            // the submesh runs test the view's occluder
}  // namespace ShapeItemFlag

/// An animation item's parameter (item+0x08)
struct AnimParam {
    float value = 0;              // +0x00: replaced by function(value + step, unk_04, unk_08, function_arg)
    float unk_04 = 0;             // +0x04: s1 of the function (meaning unknown)
    float unk_08 = 0;             // +0x08: s2 of the function (meaning unknown)
    float step = 0;               // +0x0c: written: the context's time step times the controller's rate
    uint64_t function = 0;        // +0x10: guest code address
    uint64_t function_arg = 0;    // +0x18: x0 of the function
};
/// An animation item's vtable (guest code addresses; meaning unknown, named by when they are called)
struct AnimItemVtable {
    uint64_t owner_step = 0;   // +0x18: called after the parameter step, for the controller's own model
    uint64_t apply = 0;        // +0x38: called for every item with model+0xd8
};
struct AnimItem {
    const AnimItemVtable* vtable = nullptr;   // +0x00
    AnimParam* param = nullptr;               // +0x08
};

/// Bits of AnimController::flags (+0x44)
namespace AnimFlag {
constexpr int kSkipList0Bit = 1;
constexpr int kSkipList1Bit = 2;
constexpr int kSkipList2Bit = 3;
constexpr int kEnabledBit = 4;
}  // namespace AnimFlag

/// [model+0x168]: the animation controller (game logic)
struct AnimController {
    const Model* owner = nullptr;          // +0x08: the parameters step only for this model
    int32_t list0_count = 0;               // +0x10
    AnimItem* const* list0 = nullptr;      // +0x18
    int32_t list1_count = 0;               // +0x20
    AnimItem* const* list1 = nullptr;      // +0x28
    int32_t list2_count = 0;               // +0x30
    AnimItem* const* list2 = nullptr;      // +0x38
    float rate = 0;                        // +0x40: times CullContext::time_step
    uint8_t flags = 0;                     // +0x44: see AnimFlag
};

/// [model+0x50]: the model's per-view flags (the instance culls set them, region E2 pushes the object when set)
struct ModelViewFlags {
    uint16_t views = 0;   // +0x12: bit h[V] set by the per-view cull (index bit 2 with bit 4); 0 at the entry
};

/// The instance buffer's vtable (guest code addresses)
struct InstanceBufferVtable {
    uint64_t alignment = 0;   // +0x28: the element alignment
};
/// [I+0x10], the instance buffer (game logic, system)
struct InstanceBuffer {
    const InstanceBufferVtable* vtable = nullptr;   // +0x00
    uint8_t* cpu_map = nullptr;   // +0x18: the CPU mapping; slot k of instance i at stride · (N·i + k)
    uint64_t pool_offset = 0;     // +0x20: the memory pool offset of the same
    uint64_t pool = 0;            // +0x30: the memory pool (0: no flush)
    uint32_t element_size = 0;    // +0x40
    uint16_t unk_48 = 0;          // +0x48: times unk_4a >> 4 in the flush's element index (meaning unknown)
    uint8_t unk_4a = 0;           // +0x4a
};

/// The instance buffer view the code builds at sp+0x8c0 (0x8009c7cc..0x8009c800) for the member writers
struct InstanceBufferView {
    InstanceBuffer* buffer = nullptr;   // +0x00
    uint64_t first_element = 0;         // +0x08: N · SetInstance::buffer_index (umull)
    uint64_t* dirty_mask = nullptr;     // +0x10: &SetInstance::dirty_mask
    uint16_t* slot_state = nullptr;     // +0x18: &SetInstance::slot_state
};

/// [[[g_84cb5a08]+0xa0]]: the instance members' byte offsets in an element (system)
struct InstanceMemberLayout {
    int32_t member_offset[10] = {};   // +0x04 + 0xc·m: members 0..9
    int32_t vec_member_offset = 0;    // +0xac: members 10..17 at + 0x10·(m - 10)
};
constexpr uint32_t kInstanceMemberCount = 18;   // members, each a bit of an 18-bit dirty slot field
constexpr uint32_t kInstanceScalarMembers = 10;  // members 0..9 (member 0 0x30 bytes, 5 and 7 12, the rest 4)
constexpr uint32_t kInstanceSlotDirtyMask = 0x3ffff;   // one slot's 18 member bits

/// Bits of SetInstance::flags (+0x86)
namespace SetInstanceFlag {
constexpr int kWorldDirtyBit = 1;        // rebuild the world matrix and sphere
constexpr uint16_t kEvent = 1u << 2;     // report the instance to the event sink
constexpr int kSlotCopyBit = 4;          // copy the dirty members into the current slot
constexpr uint16_t kSlotCopy = 1u << kSlotCopyBit;
constexpr int kLiveBit = 6;              // the instance is live
constexpr int kMemberWritesBit = 7;      // write members 0, 5, 7 first
constexpr uint16_t kPush = 1u << 9;      // region E2: push the instance's object
}  // namespace SetInstanceFlag

/// Fields of SetInstance::slot_state (+0x88): the current ring slot and the slot count
namespace InstanceSlot {
constexpr uint32_t kCurrentMask = 3;   // bits 0..1
constexpr int kCountShift = 2;         // bits 2..3
constexpr uint32_t kCountMask = 3;
}  // namespace InstanceSlot

/// I, an entry of InstanceSet::instances (game logic; cull::Instance and block::ShapeInstance are the same object)
struct SetInstance {
    InstanceBuffer* buffer = nullptr;       // +0x10
    const float* world_sphere = nullptr;    // +0x28: (x, y, z, r)
    uint64_t dirty_mask = 0;                // +0x78: 18 member bits per slot
    uint16_t buffer_index = 0;              // +0x84
    uint16_t flags = 0;                     // +0x86: see SetInstanceFlag
    uint16_t slot_state = 0;                // +0x88: see InstanceSlot
};

/// Bits of InstanceSet::flags (+0x70)
namespace InstanceSetFlag {
constexpr uint8_t kRebuildAll = 1u << 0;   // every instance's world matrix (set when the rows were scaled)
constexpr uint8_t kUnk3 = 1u << 3;         // cleared with kRebuildAll at the end (meaning unknown)
constexpr int kPendingBit = 4;             // with no event and no rebuild: becomes kDone (meaning unknown)
constexpr int kDoneBit = 5;                // nothing to update: the next frame only copies the live end
constexpr uint8_t kDone = 1u << kDoneBit;
}  // namespace InstanceSetFlag

/// X = [model+0x48], the instance set (game logic; the AABB and sphere are written here)
struct InstanceSet {
    Model* model = nullptr;                      // +0x08: M, the instances' model
    SetInstance* const* instances = nullptr;     // +0x10
    uint16_t instance_count = 0;                 // +0x22
    uint16_t live_end = 0;                       // +0x24: the index + 1 of the last live instance
    uint16_t live_end_next = 0;                  // +0x26: the same, counted during the update
    uint16_t live_count = 0;                     // +0x28
    float rows[12] = {};                         // +0x40..+0x6f: three rows (x, y, z scaled, w not)
    uint8_t flags = 0;                           // +0x70: see InstanceSetFlag
    float box_min[3] = {};                       // +0x74: the instances' AABB
    float box_max[3] = {};                       // +0x80
    float sphere[4] = {};                        // +0x8c: the AABB's sphere (centre, half diagonal)
};

/// Bits of Model::state (+0x12)
namespace ModelState {
constexpr uint32_t kEvent = 1u << 0;           // report the model to the event sink
constexpr int kQuerySphereBit = 2;             // region E1: the query object may move the sphere
constexpr int kQueryBoxBit = 3;                // region E1: the query object may move the box
constexpr uint32_t kQuerySphere = 1u << kQuerySphereBit;
constexpr uint32_t kScaleRows = 0x180;         // bits 7..8 on the instance set's model: scale the set's rows
constexpr uint32_t kAnimStepped = 1u << 8;     // set by the animation step, cleared by the instance set
constexpr int kSpheresDirtyBit = 9;            // update the shape spheres
constexpr uint32_t kSpheresDirty = 1u << kSpheresDirtyBit;
}  // namespace ModelState

/// Fields of Model::cycle (+0x14): a counter modulo a length, and three bits the animation step writes
namespace ModelCycle {
constexpr uint32_t kPhaseMask = 3;       // bits 0..1: the phase
constexpr int kLengthShift = 2;          // bits 2..3: the length
constexpr uint32_t kLengthMask = 3;
constexpr int kStepBitsShift = 7;        // bits 7..9: the low `length` bits set by the animation step
constexpr uint32_t kStepBits = 7u << kStepBitsShift;
}  // namespace ModelCycle

/// Bits of Model::frame_flags (+0x16)
namespace ModelFrameFlag {
constexpr uint8_t kUnk0 = 1u << 0;   // cleared at the entry (meaning unknown)
}  // namespace ModelFrameFlag

/// Bits of Model::placement_flags (+0x2fc)
namespace PlacementFlag {
constexpr uint32_t kWorldMatrixMode = 1u << 7;   // the cast model's: w3 of model_world_matrix_set_full (meaning unknown)
constexpr int kAddOffsetBit = 8;                 // add Model::offset to the shape spheres and boxes
}  // namespace PlacementFlag

/// The model (and M = InstanceSet::model, a model too; port / game logic)
struct Model {
    const ModelVtable* vtable = nullptr;                // +0x000
    uint32_t view_mask = 0;                             // +0x008: & CullContext::view_mask
    uint16_t cull_flags = 0;                            // +0x010: & the caller's flags (CullFlag)
    uint16_t state = 0;                                 // +0x012: see ModelState
    uint16_t cycle = 0;                                 // +0x014: see ModelCycle
    uint8_t frame_flags = 0;                            // +0x016: see ModelFrameFlag
    uint16_t shape_count = 0;                           // +0x024
    const uint16_t* shape_list = nullptr;               // +0x030: shape_count shape list entries
    ShapePassBits* pass_bits = nullptr;                 // +0x038
    InstanceSet* instance_set = nullptr;                // +0x048
    ModelViewFlags* view_flags = nullptr;               // +0x050
    float* sphere = nullptr;                            // +0x060: the model sphere (x, y, z, r)
    float sphere_storage[4] = {};                       // +0x068: the sphere when sphere points here
    const EventSinkVtable* event_sink = nullptr;        // +0x090: the event sink's vtable (the sink is model+0x90)
    uint64_t listener_object = 0;                       // +0x098: a member function pointer: the object,
    uint64_t listener_function = 0;                     // +0x0a0: the function or vtable offset,
    uint64_t listener_adjust = 0;                       // +0x0a8: the adjustment << 1 | virtual
    const MatrixBuffer* matrices = nullptr;             // +0x0f8
    ShapeWorldEntry* shape_entries = nullptr;           // +0x100: 0x70 bytes each in the engine
    ShapeSphere* sphere_accumulator = nullptr;          // +0x118
    const ShapeDef* const* shape_defs = nullptr;        // +0x158
    AnimController* anim = nullptr;                     // +0x168
    float offset[3] = {};                               // +0x2d0: added with PlacementFlag::kAddOffsetBit
    uint16_t placement_flags = 0;                       // +0x2fc: see PlacementFlag
};

/// x4, the calc context (the fields region A reads; game logic)
struct CullContext {
    uint32_t view_mask = 0;   // +0x3b2c: & Model::view_mask
    float time_step = 0;      // +0x3b40: times AnimController::rate (I: the frame's time step)
};

/// x2, the first view (region A reads its byte +2 only; cull::CullView is the same object)
struct FirstView {
    uint8_t flags = 0;   // +0x02: see cull::ViewFlag
};

/// The system values region A reads: the default functions it compares vtable slots with (guest code addresses),
/// the cast's type guard, the instance member layout and the NVN procs
struct EntryGlobals {
    uint64_t default_anim_step = 0;              // g_84ca3148
    uint64_t default_shape_spheres_update = 0;   // g_84ca3158
    uint64_t default_shape_def_get = 0;          // g_84ca3100
    uint64_t default_cast = 0;                   // g_84ca3010
    uint64_t default_has_listeners = 0;          // g_84cb5d20 (returns 1)
    uint64_t default_event_invoke = 0;           // g_84cd98e8 (the member function pointer call, inlined)
    uint64_t default_listener_function = 0;      // g_84cd98e0 (event_listener_default, called directly)
    uint8_t cast_type_guard = 0;                 // g_84ca3058 (bit 0: initialised; ldaprb)
    uint64_t cast_type = 0;                      // g_84ca3050, the static the guard initialises
    uint64_t cast_type_address = 0;              // &g_84ca3050 (x1 of the cast)
    uint64_t cast_type_base = 0;                 // g_84ca3060
    const InstanceMemberLayout* member_layout = nullptr;   // [[[g_84cb5a08]+0xa0]]
    uint64_t member0_writer_arg = 0;             // g_84c9dee0
    uint64_t member_writer_arg = 0;              // g_84c9ddc0
    uint64_t nvn_pool_get_flags = 0;             // [g_84cad820] (I: nvnMemoryPoolGetFlags)
    uint64_t nvn_pool_flush = 0;                 // [g_84cadbd0] (I: nvnMemoryPoolFlushMappedRange)
};

/// Bits of the NVN memory pool flags (nvnMemoryPoolGetFlags, I)
namespace NvnPoolFlag {
constexpr int kCpuCachedBit = 2;   // NVN_MEMORY_POOL_FLAGS_CPU_CACHED: the mapped range needs a flush
}  // namespace NvnPoolFlag

/// The caller's cull flags w1 (& Model::cull_flags = F). The bits 0..3 and 6 select the view loop's table entry
/// (cull/model_views.h); their effects there give the names (cull::CullFlag names the bits the view loop reads).
namespace CullFlag {
constexpr uint32_t kNearFlag = 1u << 0;        // index bit 2: the model record's near flag
constexpr int kQueryAllocBit = 1;              // index bit 1: the query words
constexpr int kQueryRotateBit = 2;             // index bit 0: the query records' rotation
constexpr int kViewTestsBit = 3;               // index bit 4: the view tests
constexpr uint32_t kViewTests = 1u << kViewTestsBit;
constexpr uint32_t kSkipCascadeCalls = 1u << 6;   // with kViewTests and no instance set: index bit 5
constexpr uint32_t kViewTestsNoCascade = kViewTests | kSkipCascadeCalls;
constexpr int kCycleStepBit = 7;               // advance Model::cycle's phase
}  // namespace CullFlag

/// What region A leaves in the frame for the dispatch and the later regions
struct EntryFrame {
    // registers
    uint32_t flags = 0;                  // w2 / [sp+0x150] / x6 at the dispatch: w1 & Model::cull_flags
    uint32_t view_mask = 0;              // w27: Model::view_mask & CullContext::view_mask
    // stack slots written by region A that the dispatch (0x8009c0f8..) or later regions read
    uint32_t arena_slot = 0;             // [sp+0x104]: w5
    CullContext* context = nullptr;      // [sp+0x148]: x4
    uint32_t view_count = 0;             // [sp+0x158]: w3
    const FirstView* views = nullptr;    // [sp+0x168]: x2
    ModelViewFlags* view_flags = nullptr;   // [sp+0xe8]: Model::view_flags
    uint32_t view_tests = 0;             // [sp+0xb8]: flags & CullFlag::kViewTests
    uint8_t dispatch_flags[6] = {};      // [sp+0x180]: index bits 5, 4, 3, 2, 1, 0 as bytes (see
                                         // cull_cpu_shapes_prepare)
    uint8_t view_records[11][0xa8] = {};   // [sp+0x188]: the view records (3 of 0x38 bytes each); see
                                           // cull_cpu_shapes_view_records_init
    EventRecord event;                   // [sp+0x188] before the records' init (overlaps record 0)
};


// ---- region E1, the env cube faces (cull::CubeModel, cull::CubeFaceSet: port/cull/types.h) ---------------------------

/// [ctx+0x2f08] as region E1 reads it (game logic; the env cube capture's state, writer unknown)
struct CubeCaptureState {
    uint8_t capturing = 0;                    // +0x540: == 1: the cube capture runs (as pass_env_cube_capture_gate)
};

/// The calc context's env cube inputs
struct CubeCaptureContext {
    cull::CubeFaceSet* face_set = nullptr;    // [ctx+0x30f0] + 0xf18, null when [ctx+0x30f0] is null
    const CubeCaptureState* state = nullptr;  // [ctx+0x2f08]
};

/// What region E1 hands region E2 (0x8009fa10)
struct CubeFacesResult {
    uint32_t result = 0;          // w22: E2 tests its bit 0 (tbnz w22, #0 at 0x8009fa2c)
    uint32_t face_mask = 0;       // w18: the face mask when face_mask_set
    bool face_mask_set = false;   // false: w18 is the register's prior value (the vfunc / gate-fail paths)
};



// ---- region E2, the shapes' view lists, and the submesh runs ----------------------------------------------------------
// The shape entry as region E2 and the submesh leaves read it (cull_submesh_next_visible, the submesh runs). Region A's
// ShapeWorldEntry is the same object (the model's 0x70-byte shape entries) with the fields region A writes.

/// A submesh of a LOD mesh (8 bytes)
struct MeshSubmesh {
    uint32_t index_offset = 0;   // +0x00: the first index's byte offset into the index buffer
    int32_t index_count = 0;     // +0x04: the index count; bit 31 set: no occluder test (0x800a097c)
};

/// A LOD mesh of the FSHP
struct ShapeLodMesh {
    const MeshSubmesh* submeshes = nullptr;   // +0x00
    const void* index_buffer = nullptr;       // +0x10: the index buffer (f_8002a5f0's object: its address through
                                              // [g_84ca9c40])
    uint32_t primitive = 0;                   // +0x24
    uint32_t index_format = 0;                // +0x28: its low 6 bits: log2 of the index size
    uint32_t base_vertex = 0;                 // +0x30
    uint16_t submesh_count = 0;               // +0x34
};

/// The shape's FSHP
struct ShapeFshp {
    const ShapeLodMesh* lod_meshes = nullptr;   // +0x18
    uint8_t lod_count = 0;                      // +0x5b
};

/// A shape entry (0x70 bytes) as the culls read it
struct ShapeCullEntry {
    const ShapeFshp* fshp = nullptr;             // +0x00
    const float* world_sphere = nullptr;         // +0x38: centre +0..+8, radius +0x10 (shape_sphere_world_update)
    const cull::CullBox* world_boxes = nullptr;  // +0x40: per LOD, per submesh (submesh_boxes_world_update)
};

/// cull_submesh_next_visible's cursor (5 words)
struct SubmeshCursor {
    int32_t next = 0;     // +0x00: the next submesh to test
    int32_t unk_04 = -1;  // +0x04: not read
    int32_t start = 0;    // +0x08: the run's first submesh
    int32_t count = 0;    // +0x0c: the run's length
    int32_t unk_10 = 0;   // +0x10: not read
};

/// The view's occluder as the submesh test reads it (O = [V+0x818])
struct SubmeshOccluder : cull::Occluder {
    float view_rows[3][4] = {};   // +0x328..+0x357: the view rows (x, y, z); row r = (R0, R1, R2, t)
    uint8_t corner_points = 0;    // +0x6df: 1: the box's 8 corners through cull_occluder_rect_points; else the inline
                                  // rectangle
};

/// A run of visible submeshes (6 bytes); a {0, 0, 0} entry ends the list
struct SubmeshRange {
    uint16_t first = 0;   // +0x00
    uint16_t count = 0;   // +0x02
    uint16_t lod = 0;     // +0x04
};

/// An item's per-view run list (L = [SI+0x78] + 0x18·view)
struct ItemSubmeshRuns {
    SubmeshRange* runs = nullptr;   // +0x00: written up to its end entry (U: its capacity); null: draw directly
    uint8_t lod = 0;                // +0x10: the LOD the list is for; kCulledLod: culled for the view
    uint8_t flags = 0;              // +0x11: see SubmeshRunsFlag
    static constexpr uint8_t kCulledLod = 0xff;
};
namespace SubmeshRunsFlag {
constexpr int kBuildBit = 0;   // build the list (else the item is only marked culled, 0x800a0700)
}  // namespace SubmeshRunsFlag

/// The guest code addresses region E2 compares vtable slots with (system)
struct ShapeListGlobals {
    uint64_t default_shape_at = 0;      // g_84ca3100: the model's vfunc +0x1f0
    uint64_t default_part_count = 0;    // g_84cb5d60: the item's vfunc +0x30
    uint64_t default_sphere = 0;        // g_84cb5d80: the item's vfunc +0x40
    uint64_t default_pass_word = 0;     // g_84cb5d88: the item's vfunc +0x60 (shape_item_pass_word 0x800a8780)
    uint64_t default_lod_test = 0;      // g_84cb5d90: the item's vfunc +0x50
    uint64_t default_sphere_test = 0;   // g_84cb5928: the sun shadow's sphere class function
};
constexpr uint64_t kShapeItemPassWord = 0x800a8780u;   // shape_item_pass_word's image address (0x800a2aec compares)

/// A view list record (0x18 bytes)
struct ShapeListRecord {
    uint64_t sort_key = 0;                      // +0x00
    uint32_t mask = 0;                          // +0x08: the camera / cascade mask
    uint16_t sub_index = 0;                     // +0x0c
    uint16_t state = 0;                         // +0x0e: RecordState (class, group, LOD) and ShapeRecordFlag
    const struct ShapeListItem* item = nullptr; // +0x10
};

/// ShapeListRecord::state bits above RecordState's
namespace ShapeRecordFlag {
constexpr uint32_t kMaterial20 = 0x400;   // the material's flag bit 20 (meaning unknown)
constexpr uint32_t kMaterial25 = 0x800;   // the material's flag bit 25 with the variant's kSecondQueue (meaning unknown)
}  // namespace ShapeRecordFlag

/// A queue of the view cache (0x10 bytes)
struct ShapeListQueue {
    ShapeListRecord** records = nullptr;   // +0x00
    uint16_t count = 0;                    // +0x08
};

/// The queues (ShapeViewCache::queues)
namespace ShapeQueue {
constexpr int kCount = 6;
constexpr int kFirst = 0;          // the camera records (kSecondQueue clear: 1)
constexpr int kThirdA = 2;         // the third records (kSecondQueue set)
constexpr int kThirdB = 3;         // the third records (kSecondQueue clear)
constexpr int kShadow = 4;         // the cascade records
constexpr int kSecond = 5;         // the second camera records (no ShapeListParams::queues_used bit)
}  // namespace ShapeQueue

/// The per-view cache of the model's records (0x78 bytes; R = [D+0] + 0x78·view)
struct ShapeViewCache {
    ShapeListRecord* records = nullptr;           // +0x00 (U: capacity)
    ShapeListQueue queues[ShapeQueue::kCount];    // +0x08..+0x67
    uint64_t key = 0;                             // +0x68: the view record's camera and record masks it was built for
    uint32_t word = 0;                            // +0x70: the view record's bytes +0x18..+0x1b it was built for
    uint8_t flags = 0;                            // +0x74: bit 0: rebuild (ViewCacheFlag::kRebuild)
};

/// A material as region E2 reads it ([D+8] + 0x14·k)
struct ShapeListMaterial {
    uint32_t flags = 0;        // +0x00: bits 20, 22, 25 (see ShapeListMaterialFlag)
    uint8_t state_class = 0;   // +0x10: bits 0..3 into the record state
    uint8_t view_mask = 0;     // +0x11: and-ed with ShapeListView::view_bits
};
namespace ShapeListMaterialFlag {
constexpr uint32_t kState20 = 1u << 20;     // record state |= ShapeRecordFlag::kMaterial20
constexpr uint32_t kThirdMask22 = 1u << 22; // the third record's mask form
constexpr uint32_t kState25 = 1u << 25;     // record state |= ShapeRecordFlag::kMaterial25
}  // namespace ShapeListMaterialFlag

/// A material's per-view variant ([D+0x10] + 0xc·(variant_count · material + view))
struct MaterialViewVariant {
    uint8_t flags = 0;         // +0x04: see VariantFlag
    uint8_t shadow_mask = 0;   // +0x05: and-ed with the view record's shadow bits
    uint32_t camera_mask = 0;  // +0x08: and-ed with the view record's record mask
};
namespace VariantFlag {
constexpr uint32_t kFirstRecord = 1u << 0;   // the camera record
constexpr uint32_t kThirdRecord = 1u << 2;   // the third record
constexpr uint32_t kLodTests = kFirstRecord | kThirdRecord;   // either: the LOD test runs
constexpr int kSecondQueueBit = 3;           // the records go to the second queues (and the second record may follow)
constexpr uint32_t kSecondQueue = 1u << kSecondQueueBit;
constexpr uint32_t kPassWord3 = 1u << 4;     // the pass word index 3 (else 0)
}  // namespace VariantFlag

/// [model+0x38] as region E2 reads it
struct ShapeListParams {
    ShapeViewCache* view_caches = nullptr;          // +0x00: variant_count of them
    const ShapeListMaterial* materials = nullptr;   // +0x08 (0x14 bytes each)
    const MaterialViewVariant* variants = nullptr;  // +0x10
    uint32_t queues_used = 0;                       // +0x18: written (region A zeroes it, 0x8009bbe4)
    uint8_t variant_count = 0;                      // +0x20: the variants per material = the view caches
    uint8_t camera = 0;                             // +0x22: the camera index of the views
};

/// A view's list (V+0x1f8 + 0x100k)
struct ViewShapeList {
    ShapeListRecord** entries = nullptr;   // +0x00
    int32_t count = 0;                     // +0x0c (ldadd in the engine)
};

/// A view camera as region E2 reads it
struct ShapeListCamera {
    float side_planes[4][4] = {};   // +0x08: (nx, ny, nz, w)
    float view_rows[3][4] = {};     // +0xa8: rows x, y, z
    float near_distance = 0;        // +0x1c8
    float lod_scale = 0;            // +0x1e4
};

/// A view (0x830 bytes)
struct ShapeListView {
    uint16_t view_index = 0;                              // +0x00
    uint8_t view_bits = 0;                                // +0x03
    const ShapeListCamera* cameras[28] = {};              // +0x18 + 8c (cull_view_setup 0x807cd6bc..0x807cda10)
    const cull::CullVolume* cull_volumes[28] = {};        // +0xf8 + 8c (= cameras[c] + 0x290 in the engine)
    ViewShapeList lists[ShapeQueue::kCount];              // +0x1f8 + 0x100k (stride 0x100 in the engine)
    const SubmeshOccluder* occluder = nullptr;            // +0x818
};

/// A view record of the model (its view and what the cache was built for)
struct ShapeViewRecord {
    ShapeListView* view = nullptr;   // +0x00: null ends the records
    uint32_t camera_mask = 0;        // +0x10
    uint32_t record_mask = 0;        // +0x14
    uint32_t bytes = 0;              // +0x18..+0x1b
    float lod_distance = 0;          // +0x20
    uint8_t shadow_lod() const { return (uint8_t)(bytes >> 8); }   // +0x19: the cascade records' LOD nibble
    uint8_t lod() const { return (uint8_t)(bytes >> 16); }         // +0x1a
    uint8_t flags() const { return (uint8_t)(bytes >> 24); }       // +0x1b: see ViewRecordByte
};
namespace ViewRecordByte {
constexpr uint32_t kThirdAlways = 1u << 0;       // the third record without VariantFlag::kThirdRecord
constexpr uint32_t kSortHigh = 1u << 1;          // sort key bit 63
constexpr uint32_t kLodTest = 1u << 3;           // the LOD test runs (else drawn)
constexpr uint32_t kCascades = 1u << 4;          // the cascade test runs
constexpr uint32_t kRebuild = 0x18;              // either: rebuild the cache
constexpr int kSecondRecordBit = 5;              // the second camera record
constexpr uint32_t kShadowLow = 1u << 6;         // the shadow bits take the camera mask's bits 5..8
}  // namespace ViewRecordByte

/// The item's slots ([SI+0x68])
struct ItemSlots {
    const ShapeFshp* fshp = nullptr;   // +0x08
    uint32_t pass_words[10] = {};      // +0x38 + 0x40k
};

/// [[SI+8]+0x38]
struct ItemMaterials {
    const ShapeListMaterial* materials = nullptr;   // +0x08
};

/// The item's model ([SI+8])
struct ShapeListItemModel {
    const ItemMaterials* params = nullptr;           // +0x38
    const float* sphere = nullptr;                   // +0x60: (x, y, z, r)
    bool sphere_inline = true;                       // sphere == model+0x68: take the shape entry's
    const ShapeCullEntry* shape_entries = nullptr;   // +0x100
};

/// The item's vtable (guest code addresses)
struct ShapeListItemVtable {
    uint64_t part_count = 0, part_box = 0, sphere = 0, lod_test = 0, pass_word = 0;   // +0x30, +0x38, +0x40, +0x50, +0x60
};

/// A shape item (SI) as region E2 reads it (another view of render::ShapeItem / block::ShapeItem)
struct ShapeListItem {
    const ShapeListItemVtable* vtable = nullptr;   // +0x00
    const ShapeListItemModel* model = nullptr;     // +0x08
    uint16_t entry_index = 0;                      // +0x18
    uint16_t material_index = 0;                   // +0x1a
    uint16_t flags = 0;                            // +0x1e: bit 2 the record group; bits 4..7 the LOD limit
    uint8_t key_low = 0;                           // +0x20
    uint16_t key_high = 0;                         // +0x22
    uint32_t draw_flags = 0;                       // +0x54: see ShapeItemFlag
    const ItemSlots* slots = nullptr;              // +0x68
    ItemSubmeshRuns* submesh_runs = nullptr;       // +0x78: per view
    const void* slot_object = nullptr;             // +0x80
};

/// An instance of the model's instance set as the tail push reads it
struct ShapeListInstance {
    uint16_t flags = 0;                  // +0x86: bit 9: push
    const void* push_object = nullptr;   // +0x90
    uint16_t push_count = 0;             // h[push_object+0x12]
    static constexpr uint32_t kPush = 0x200;
};

struct ShapeListInstanceSet {
    const ShapeListInstance* const* instances = nullptr;   // +0x10
    uint16_t count = 0;                                    // +0x24
};

/// The model as region E2 reads it
struct ShapeListModel {
    uint64_t shape_at = 0;                              // [[model]+0x1f0]
    uint16_t shape_count = 0;                           // +0x24
    const uint16_t* shape_indices = nullptr;            // +0x30
    ShapeListParams* params = nullptr;                  // +0x38
    const ShapeListInstanceSet* instance_set = nullptr; // +0x48
    const void* push_object = nullptr;                  // +0x50
    uint16_t push_count = 0;                            // h[push_object+0x12]
    ShapeListItem* const* shapes = nullptr;             // +0x158
};

/// The calc context's push list ([ctx+0x3b70])
struct PushList {
    int32_t count = 0;                  // +0x08 (ldadd)
    int32_t capacity = 0;               // +0x0c
    const void** entries = nullptr;     // +0x10
};

/// The calc context as region E2 reads it
struct ShapeListContext {
    cull::ShadowContext shadows;        // ctx+0xae0..: +0xd58, +0xd60, +0xd88
    PushList* push_list = nullptr;      // +0x3b70
    const void* slot_context = nullptr; // +0x3b78
};

/// The locals vfunc +0x50 (the LOD test) gets (x29-0xc0..-0x68); it may change them
struct ShapeViewLocals {
    uint32_t view = 0;                              // -0xc0
    uint32_t camera = 0;                            // -0xbc
    int32_t lod = 0;                                // -0xb8
    const ShapeListCamera* cam = nullptr;           // -0xb0
    const SubmeshOccluder* occluder = nullptr;      // -0xa8
    const cull::CullVolume* cull_volume = nullptr;  // -0xa0
    const void* slot = nullptr;                     // -0x98
    float* lod_distance_out = nullptr;              // -0x90 = &lod_distance
    float lod_distance = 0;                         // -0x68: the view record's per item; the default LOD test writes
                                                    // (near - (zv + r)) · lod_scale
};

}  // namespace hr::port::render
