// The instance and camera records the per-view culls and the LOD choice share. Each struct mirrors one engine object;
// a field's engine offset is in its trailing comment. The ports take these structs as inputs and never read engine
// memory. Owners: "game logic" (written by the game's update, comes from a capture), "file" (a file's value),
// "port" (written by another port), "unknown" (writer not found).
//
// Verified layout (offsets against the readers' asm, 2026-11-27): Instance and InstanceViewRecord against
// cull_instances_view 0x8363c470 and the instance LOD choice 0x836b82e0; CameraRecord against cull_instances_view.
// The view loop's types (ViewCamera, CullView, ModelCullParams, ViewCullRecord) against cull_model_views_31
// 0x8365d720, cull_model_sphere_view_test 0x835c1d10 and cull_camera_aabb_test5 0x8356d490 (from hr/port/ccs_types.h).
#pragma once

#include <cstdint>

#include "port/cull/camera_aabb.h"

namespace hr::port::cull {

struct InstanceViewRecord;
struct InstanceResource;

/// One instance of a model's instance set ([[model+0x48]+0x10][i]). Placement and the per-view results; the cull
/// writes the view records and the LOD nibbles, the game logic the rest.
struct Instance {
    InstanceViewRecord* view_records = nullptr;   // +0x08: one 0x40-byte record per view, view_records[view]
    uint64_t unk_10 = 0;                          // +0x10: copied to the visible entry +0 (meaning unknown)
    const InstanceResource* resource = nullptr;   // +0x18: the instance's model resource (the LOD reads its readiness)
    const float* world_sphere = nullptr;          // +0x28: the bounding sphere (x, y, z, r), world space
    uint32_t lod_nibbles = 0;                     // +0x6c: the per-view LOD, 4 bits per view (cull_instance_lod_nibble_store)
    uint32_t view_mask = 0;                       // +0x70: bit v set when the instance is in view v
    uint64_t unk_78 = 0;                          // +0x78: state bits the LOD flush sets (cull/bookkeeping.h
                                                  // InstanceStateBit; meaning unknown)
    uint32_t unk_80 = 0;                          // +0x80: copied to the visible entry +0x20 (meaning unknown)
    uint16_t unk_84 = 0;                          // +0x84: a stride in the visible entry's index (meaning unknown)
    uint16_t flags = 0;                           // +0x86: see InstanceFlag
    uint16_t unk_88 = 0;                          // +0x88: bits 0..1 and 2..3 form the visible entry's index
    uint64_t unk_90 = 0;                          // +0x90: copied to the visible entry +8 when InstanceFlag::kEntryFrom90
};

/// Bits of Instance::flags (+0x86)
namespace InstanceFlag {
constexpr uint16_t kDraw = 1u << 0;            // the instance is drawn
constexpr int kContextBit = 3;
constexpr uint16_t kContext = 1u << kContextBit;   // the cull context's flag (meaning unknown)
constexpr uint16_t kLodChanged = 1u << 5;      // set when the stored LOD nibble changes
constexpr int kHasRecordsBit = 6;
constexpr uint16_t kHasRecords = 1u << kHasRecordsBit;   // the view records are valid
constexpr int kEntryFrom90Bit = 9;
constexpr uint16_t kEntryFrom90 = 1u << kEntryFrom90Bit; // the visible entry's +8 comes from +0x90 (and +0x90 is
                                                         // the instance's depth bits object)
}  // namespace InstanceFlag

/// An instance's record for one view (Instance::view_records[view], 0x40 bytes in the engine). The cull fills it
/// and the LOD choice reads and completes it.
struct InstanceViewRecord {
    const uint8_t* lod_source = nullptr;   // +0x00: &lod (the computed LOD), or a byte holding a forced LOD
    uint32_t visibility_mask = 0;          // +0x08: bit 0 the view, bits 5..8 the shadow cascades
    float screen_size = 0;                 // +0x0c: the projected size p = -(C.inv_tan_half_fovy · r) / z
    float view_depth = 0;                  // +0x10: the view-space z of the sphere's centre (negative in front)
    uint8_t lod = 0;                       // +0x14: the chosen LOD
    uint8_t occluder_bits = 0;             // +0x15: the occluder test's bits 1..2 (LodQuery::occluder_bits)
    uint8_t flags = 0;                     // +0x16: bit 0 keeps the stored LOD
    uint64_t query_block = 0;              // +0x18: the occlusion query block handle (cull_query_rotate writes it);
                                           // copied to the visible entry +0x10
    uint32_t query_slot_count = 0;         // +0x28: its slot count (cull_query_rotate_pair; 0 for cull_query_rotate);
                                           // copied to the visible entry +0x18
};

/// Bits of InstanceViewRecord::visibility_mask
namespace ViewMask {
constexpr uint32_t kView = 1u << 0;
constexpr uint32_t kCascade0 = 1u << 5;              // bits 5..8: the shadow cascades
constexpr uint32_t kCascades = 0xfu << 5;
constexpr int kSecondCameraBit = 3;
constexpr uint32_t kSecondCamera = 1u << kSecondCameraBit;   // ViewCullRecord: the view's second camera also sees it
constexpr int kCascade0Bit = 5;
constexpr uint32_t kBit9 = 1u << 9;                  // ViewCullRecord::full_mask: from CullView::cull_bits bit 4 (meaning unknown)
constexpr uint32_t kCamera0Views = 0x3;              // a record of camera index 0 owns bits 0 and 1 (else bit 1 << index)
}  // namespace ViewMask

/// Bits of InstanceViewRecord::flags (+0x16)
namespace ViewRecordFlag {
constexpr uint8_t kKeepLod = 1u << 0;   // keep the stored LOD
}  // namespace ViewRecordFlag

/// A view's camera record ([V + 0x18 + 8·k], k = b[[model+0x38]+0x22]); game logic (the camera, cull_view_setup)
struct CameraRecord {
    float side_planes[4][4] = {};   // +0x08..+0x47: the 4 side planes (nx, ny, nz, d), view space
    float view_rows[3][4] = {};     // +0xa8..+0xd7: the view matrix rows
    float near_distance = 0;        // +0x1c8
    float inv_tan_half_fovy = 0;    // +0x1e0: 1 / tan(fovy / 2)
};

// ---- the model view loop (cull_model_views_*, its leaf tests, the per-view instance cull's template entries) --------

struct Occluder;
struct ViewCamera;

/// A camera record C = [V + 0x18 + 8k] in full (game logic: cull_view_setup). record holds the words the instance
/// cull and the LOD choice read; the view loop and its tests read the rest.
struct ViewCamera {
    CameraRecord record;                 // +0x08 planes, +0xa8 view rows, +0x1c8 near, +0x1e0 1 / tan(fovy / 2)
    float view_columns[4][4] = {};       // +0x108 + 0x10·c + 4·i: a 4x4 matrix by columns (the second camera's view
                                         // transform)
    float fade_scale = 0;                // +0x1e4: the record's fade (near - (z + r)) · fade_scale, clamped to [0, 1]
    CameraWorldBounds world_bounds;      // +0x1f0..+0x267 (cull_camera_aabb_test5)
};

/// Bits of CullView::flags (b[V+2])
namespace ViewFlag {
constexpr int kCascadeIndexBit = 0;     // with the model's cascade bit 5: the view loop's index bit 3 (cull_cpu_shapes)
constexpr int kSecondCameraBit = 1;     // with ModelCullFlag::kSecondCameraBit: test the second camera
constexpr int kRecordFlag5Bit = 3;      // copied to ViewCullRecord::flags bit 5 (meaning unknown)
}  // namespace ViewFlag

/// Bits of CullView::cull_bits & ModelCullParams::cull_bits
namespace ViewCullBit {
constexpr int kMaskBit9Bit = 4;         // sets ViewMask::kBit9 in the record's full mask
constexpr int kCascadesBit = 5;         // the model's cascade bits 0..3 go into the record's mask bits 5..8
}  // namespace ViewCullBit

/// The view V (0x830 bytes each in the engine; game logic: cull_view_setup)
struct CullView {
    uint16_t view_index = 0;                    // +0x000: the view's bit index
    uint8_t flags = 0;                          // +0x002: see ViewFlag
    uint8_t unk_03 = 0;                         // +0x003: & ModelCullParams::unk_31 into ViewCullRecord::unk_18
    float near_flag_depth = 0;                  // +0x004: z + r below it sets ViewCullRecord::flags bit 1 (index bit 2)
    float view_depth_limit = 0;                 // +0x008: the LOD choice's LodQuery::view_depth_limit
    uint32_t cull_bits = 0;                     // +0x010: see ViewCullBit
    const ViewCamera* const* cameras = nullptr; // +0x018 + 8k: the camera records, k < 28 (cull_view_setup 0x807cd6bc..)
    const ViewCamera* second_camera = nullptr;  // +0x030: the camera slot k = 3 (ViewMask::kSecondCamera)
    const Occluder* occluder = nullptr;         // +0x818 (the view test's flags bit 4)
};

/// Bits of ModelCullParams::flags (b[m38+0x24])
namespace ModelCullFlag {
constexpr int kSecondCameraBit = 1;     // with ViewFlag::kSecondCameraBit: test the second camera
constexpr int kKeepEmptyBit = 2;        // keep a record whose mask is 0 (it still gets a LOD)
}  // namespace ModelCullFlag

/// [model+0x38] (port / file: the model's resource)
struct ModelCullParams {
    uint8_t camera_index = 0;   // +0x22: the camera record index k; also the mask bit a culled record loses (0: bits 0, 1)
    uint8_t lod_bias = 0;       // +0x23: added to the LOD for ViewCullRecord::biased_lod
    uint8_t flags = 0;          // +0x24: see ModelCullFlag
    uint32_t cull_bits = 0;     // +0x2c: bits 0..3 the cascades (ViewMask bits 5..8), bits 4, 5 see ViewCullBit;
                                // its low byte is the cascade mask of the cascade tests
    uint8_t unk_31 = 0;         // +0x31: & CullView::unk_03 into ViewCullRecord::unk_18
};

/// ModelCullParams::cull_bits bits 0..3: the model's cascades (into ViewMask bits 5..8)
constexpr uint32_t kModelCascadeBits = 0xf;

/// Bits of ViewCullRecord::flags (b[R+0x1b])
namespace RecordFlag {
constexpr int kNearDepthBit = 1;        // z + r below CullView::near_flag_depth (the instance cull sets it too)
constexpr uint8_t kNearDepth = 1u << kNearDepthBit;
constexpr int kFlags8Bit3Bit = 3;
constexpr uint8_t kFlags8Bit3 = 1u << kFlags8Bit3Bit;   // from the loop's flags bit 8 or index bit 5 (meaning unknown)
constexpr uint8_t kFlags8Bits = 0x18;      // bits 3 and 4 (with index bit 3)
constexpr int kView5Bit = 5;            // from ViewFlag::kRecordFlag5Bit
constexpr int kCascadeTestBit = 6;      // the cascade tests run (from ViewCullBit::kCascadesBit)
}  // namespace RecordFlag

/// ViewCullRecord::unk_14 after the finish
constexpr uint32_t kRecordUnk14Initial = 0xffffffffu;   // the view loop's start value (meaning unknown)
constexpr uint32_t kRecordUnk14Culled = 1u << 29;   // set when the view's bits are gone (meaning unknown)

/// R, one per tested view (0x38 bytes each, the view loop's array sp_8d8; the per-view instance cull's context x1)
struct ViewCullRecord {
    const CullView* view = nullptr;                 // +0x00
    const ModelCullParams* model_params = nullptr;  // +0x08: [model+0x38]
    uint32_t mask = 0;                              // +0x10: see ViewMask (the view bit(s), the second camera, the cascades)
    uint32_t unk_14 = 0;                            // +0x14: -1, then kRecordUnk14Culled by the finish
    uint8_t unk_18 = 0;                             // +0x18: CullView::unk_03 & ModelCullParams::unk_31
    uint8_t biased_lod = 0;                         // +0x19: min(lod_bias + lod, n - 1)
    uint8_t lod = 0;                                // +0x1a
    uint8_t flags = 0;                              // +0x1b: see RecordFlag
    float max_depth = 0;                            // +0x1c: -FLT_MAX, then z + r
    float fade = 0;                                 // +0x20: 1, then the camera fade
    uint32_t full_mask = 0;                         // +0x24: the mask before the tests
    float screen_size = 0;                          // +0x28
    uint8_t min_lod = 0;                            // +0x2c: 0 at the init
    uint32_t occluder_bits = 0;                     // +0x30: the occluder test's bits 1..2
};

/// Bits of the cull flags F the view loop and the per-view instance culls take (x6 / w4; & 0xffff to the callees)
namespace CullFlag {
constexpr int kViewTestBit = 3;         // the view tests run (the view loop's index bit 4)
constexpr int kOccluderBit = 4;         // the view tests include the occluder (CullView::occluder)
constexpr uint32_t kLodCount = 1u << 5; // n = the model's LOD count (else 1)
constexpr int kRecordFlags8Bit = 8;     // RecordFlag::kFlags8Bit3 (and bit 4 with index bit 3)
}  // namespace CullFlag

// ---- the model's query object ([model+0x90]): the virtual gate and adjust the culls call -------------------------

/// Hook (virtual, [[model+0x90]+0x10] called with model+0x90): the query object's gate; its bit 0 lets the adjust
/// call below move a sphere or box copy (and-ed with the model's ModelQueryFlag bit). The model view loop, the
/// per-view instance cull and model_cube_cull call the same slot.
uint32_t query_object_gate(const void* query_object);

/// Bits of the model's h[model+0x12] the culls test with the gate
namespace ModelQueryFlag {
constexpr int kMoveSphereBit = 2;
constexpr uint32_t kMoveSphere = 1u << kMoveSphereBit;   // the adjust call may move the sphere (kind 2)
constexpr int kMoveBoxBit = 3;
constexpr uint32_t kMoveBox = 1u << kMoveBoxBit;         // the adjust call may move the box (kind 3)
}  // namespace ModelQueryFlag

/// The kind word of the adjust call's record (+0x00)
enum class QueryKind : uint32_t {
    kSphere = 2,   // +0x30: the sphere copy (x, y, z, r)
    kBox = 3,      // +0x38 / +0x40: the box min / max copies
};

// ---- the env cube faces' model cull (model_cube_cull 0x8366c1d0, cull_cube_record_add 0x8360aa50) ----------------
// From hr/port/ccs_cube_types.h. The set is the env cube capture manager's: [ctx+0x30f0] is the manager that
// pass_env_cube_capture_gate 0x80288be0 reads; its +0xf18 is the face count of this frame and +0xf20 the face cameras
// (that they are the cube faces is what hr/renderer.cpp's own reading says, I).

struct CubeShape;

/// A face camera c = [set + 8 + 8k] (game logic: the env cube camera; writer unknown)
struct CubeFaceCamera {
    float side_planes[4][4] = {};    // +0x08..+0x47: four planes (nx, ny, nz, d), view space (ld4: plane j)
    float view_columns[4][4] = {};   // +0x108..+0x147: the view matrix by columns (x, y, z, translation)
    float near_distance = 0;         // +0x1c8
    float far_distance = 0;          // +0x1cc
    CameraWorldBounds world_bounds;  // +0x1f0..+0x267 (cull_camera_aabb_test)
};

/// The record (0x18 bytes) the cube cull writes into the set's record buffer (port: written by cull_cube_record_add)
struct CubeShadowRecord {
    uint64_t key = 0;                  // +0x00: h[shape+0x22] << 48 | (b[shape+0x20] | key_middle << 8) << 12
    uint32_t face_mask = 0;            // +0x08
    uint16_t unk_0c = 0;               // +0x0c: 0
    uint16_t lod_material = 0;         // +0x0e: (lod & 0xf) << 6 | (h[shape+0x1e] << 2 & 0x10) | (the material nibble & 0xf)
    const CubeShape* shape = nullptr;  // +0x10
};

/// [set+0x210] (game logic: the frame's record buffer)
struct CubeRecordBuffer {
    int32_t capacity = 0;                    // +0x08 (records)
    CubeShadowRecord* records = nullptr;     // +0x10
};

/// [set+0x218 + 8·sel] (game logic: I, the cube key jobs' lists)
struct CubeKeyList {
    CubeShadowRecord** entries = nullptr;    // +0x20 (no capacity test in the code)
    int32_t count = 0;                       // +0x2c: the counter (ldadd in the engine)
};

/// The face set: [ctx+0x30f0] + 0xf18 (x1 of model_cube_cull; game logic)
struct CubeFaceSet {
    int32_t face_count = 0;                         // +0x000 (mgr+0xf18): this frame's (read signed)
    int32_t lod_limit = 0;                          // +0x004: min with the model's LOD count - 1
    const CubeFaceCamera* face_cameras[64] = {};    // +0x008..+0x207
    int32_t* record_counter = nullptr;              // +0x208: ldadd in the engine
    CubeRecordBuffer* record_buffer = nullptr;      // +0x210
    CubeKeyList* key_lists[2] = {};                 // +0x218, +0x220: list 1 when the material nibble & 6
};

/// [model+0] (guest code addresses)
struct CubeModelVtable {
    uint64_t shape_at = 0;      // +0x1f0: the shape of an index (default g_84ca3100: [[model+0x158] + 8·index])
    uint64_t cube_cull = 0;     // +0x258: the cube cull (default 0x8366c1d0, model_cube_cull)
};

/// [model+0x90]'s vtable (guest code addresses)
struct QueryObjectVtable {
    uint64_t adjust = 0;        // +0x00: may change the bounds copy (query_object_adjust)
    uint64_t gate = 0;          // +0x10: query_object_gate (g_84cb5d20: returns 1, 0x8366cb30: returns 0)
};

/// Bits of a material's cube byte (CubeModelParams::materials + 0x14·i + 0)
constexpr uint8_t kMaterialCastsIntoCube = 0xc;   // bits 2..3
constexpr uint64_t kMaterialStride = 0x14;        // the material table's entry size

/// [model+0x38] as the cube cull reads it (port: the model resource)
struct CubeModelParams {
    const uint8_t* materials = nullptr;   // +0x08: 0x14 bytes each: b+0 kMaterialCastsIntoCube, b+0x10 bits 0..3 the
                                          // nibble (bits 1..2: list 1)
    uint32_t cube_lists = 0;              // +0x18: written: bit 5 + sel, the lists the model went into
    uint8_t flags = 0;                    // +0x24: bit 5: the cube cull runs
};
constexpr uint32_t kCubeListBit0 = 0x20;  // CubeModelParams::cube_lists: list sel sets bit 5 + sel

/// [model+0x48], the instance set's world box (port)
struct InstanceSetBounds {
    float box_min[3] = {};                // +0x74
    float box_max[3] = {};                // +0x80
};

/// x0, the model as the cube cull reads it (port / game logic)
struct CubeModel {
    const CubeModelVtable* vtable = nullptr;        // +0x000
    uint32_t view_result = 0;                       // +0x00c: written: the views' result (0x8009f9fc)
    uint16_t query_flags = 0;                       // +0x012: see ModelQueryFlag
    uint8_t lod_count = 0;                          // +0x017
    uint16_t shape_count = 0;                       // +0x024
    const uint16_t* shape_indices = nullptr;        // +0x030: shape_count entries
    CubeModelParams* params = nullptr;              // +0x038
    const InstanceSetBounds* instance_set = nullptr;   // +0x048
    const float* sphere = nullptr;                  // +0x060: (x, y, z, r), world
    const QueryObjectVtable* query_vtable = nullptr;   // +0x090: the vtable of the object at model+0x90
    const void* query_object = nullptr;             // &model+0x90 (the hooks' this)
    const CubeShape* const* shapes = nullptr;       // +0x158
};

/// [shape+0x68]
struct ShapeKeySource {
    int32_t key_middle = 0;                    // +0x1f8: the key's middle field (the default vfunc +0x60 with 7)
};

/// [shape+0] (guest code addresses)
struct CubeShapeVtable {
    uint64_t key_middle = 0;                   // +0x60: default g_84cb5d88: [[shape+0x68]+0x1f8]
};

/// A shape item (port: the model's shapes)
struct CubeShape {
    const CubeShapeVtable* vtable = nullptr;   // +0x00
    const CubeModel* model = nullptr;          // +0x08: the owner model (its params' material table)
    uint16_t material_index = 0;               // +0x1a
    uint16_t unk_1e = 0;                       // +0x1e: bit 2 goes to CubeShadowRecord::lod_material bit 4
    uint8_t unk_20 = 0;                        // +0x20: the key's low field
    uint16_t unk_22 = 0;                       // +0x22: the key's high field
    const ShapeKeySource* key_source = nullptr;   // +0x68
};

/// The query object's adjust record for the cube cull (inline: sp+0x8c0..+0x907; model_cube_cull: sp+0x28..+0x6f)
struct CubeQuery {
    QueryKind kind = QueryKind{};              // +0x00
    const CubeModel* model = nullptr;          // +0x08
    uint64_t unk_10 = 0, unk_18 = 0;           // +0x10, +0x18: 0
    uint32_t face_index = 0;                   // +0x20 (+0x24 is not written, unknown)
    const CubeFaceCamera* camera = nullptr;    // +0x28: the face camera
    float* sphere = nullptr;                   // +0x30: kSphere: the sphere copy; kBox: null
    float* box_min = nullptr;                  // +0x38: kBox: the box min copy; kSphere: null
    float* box_max = nullptr;                  // +0x40: kBox: the box max copy; kSphere: null
};

/// The globals the code compares vtable slots with (guest code addresses; system)
struct CubeGlobals {
    uint64_t default_shape_at = 0;             // g_84ca3100: the default model vfunc +0x1f0
    uint64_t gate_returns_one = 0;             // g_84cb5d20: a query gate that returns 1 (inlined as 1)
    uint64_t default_shape_key = 0;            // g_84cb5d88: the default shape vfunc +0x60
};

constexpr uint64_t kModelCubeCullDefault = 0x8366c1d0;   // adrp + add at 0x8009fb5c (an image constant)
constexpr uint64_t kQueryGateOff = 0x8366cb30;           // `mov w0, wzr; ret` (0x800a2754)

/// Hook (virtual, [[model+0x90]+0] called with model+0x90 and the record): may rewrite the copy the record points to
void query_object_adjust(const void* query_object, CubeQuery& q);

/// Hook (virtual, [[model+0]+0x1f0] with (model, index)) when it is not g_84ca3100: the shape of the index
const CubeShape* model_shape_at(const CubeModel& model, uint32_t index);

/// Hook (virtual, [[shape+0]+0x60] with (shape, 7)) when it is not g_84cb5d88: the key's middle field
int32_t shape_key_middle(const CubeShape& shape, uint32_t which);

/// Hook (virtual, [[model+0]+0x258] with (model, set, box)) when it is not 0x8366c1d0: the model's cube cull, w0 the
/// result (as model_cube_cull)
uint32_t call_model_cube_cull(CubeModel& model, CubeFaceSet& set, bool box);

}  // namespace hr::port::cull
