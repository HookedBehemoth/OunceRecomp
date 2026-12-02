// Field models only (no code): each member is checked by the verification of the port that reads it. Verified with
// their ports: every member except the four below (shape_item_create / shape_item_init / instance_set_create /
// shape_item_lod, instance_setup_path_flags / _options / _user_data, view_param_set, lod_table_write,
// unit_info_create, probe_point_update). UNVERIFIED (model/instance_setup_tail.cpp, not yet verified):
// ShapeResourceObject::name (+0x680) and name_hash (+0x68c), ModelFileInfo::name (+0x3d0) and name_hash (+0x3dc).
//
// The engine objects the model's shape item setup reads and writes: the model unit (ModelUnit, vtable 0x84c28cc8), its
// init record and instancing block (model_unit_init 0x8051c740's x1 and [x1+0x20]), the instance set X =
// [unit+0x48] (vtable 0x84c324b0), the shape entries and their bfres FSHP, the shape resource SR, the unit's
// materials and the shape item SI (0x88 bytes, three classes). Each struct holds the fields the setup touches, the
// engine offset in each field's trailing comment (not a memory layout); unk_<off> fields have no known meaning beyond
// the use cited (rule C).
//
// Same engine objects as: ModelUnitSetup = model::ModelUnit (model/types.h) / render::DrawModel; ShapeItemObject =
// render::ShapeItem (render/job_record_types.h, whose PathFlag names the path flags); InstanceSetObject =
// render::InstanceSet (render/cull_cpu_shapes_types.h); ShapeFile = draw::Fshp; ShapeResourceObject =
// render::ShapeResource. They are separate structs here because those headers carry only their readers' fields and
// may not be edited by this batch; a merge keeps the offsets.
//
// Owners: the unit, its entries and items "port" (this setup, from the bfres model); the FSHP and SR "file + load";
// the materials' resources "file"; the init record and instancing block "game logic" (the caller that builds the
// model: see libs gsys_ModelItems.cpp for which callers pass an instancing block).
#pragma once

#include <cstdint>

namespace hr::port::model {

struct Allocator;            // an engine heap: vfunc +0x30 (heap, size, align) allocates (allocator_alloc)
struct InstanceObject;       // one instance of an instance set (0x98 bytes; f_835b1fb0 constructs it)
struct OcclusionQuery;       // the shape item's occlusion query object (0x38 bytes; f_83607c20 / f_83607ce0)
struct InstanceSetManager;   // [[g_84ca9cc0]+0x50]: registers instance sets (vfunc +0x78)
struct UnitViewTable;        // [unit+0x40] + 0x100·v (model/view_param_set.h)
struct ModelFile;
struct ShapeItemObject;
struct ModelUnitSetup;

// ---- guest addresses --------------------------------------------------------------------------------------------

/// The shape item classes (vtable addresses stored at SI+0)
namespace ShapeItemVtable {
constexpr uint64_t kDefault = 0x84c2a130;    // f_8051dac0 (unit vfunc +0x318); +0x58 draw_occlusion_helper 0x80078fc0
                                             // (= [g_84cb5dc0], the record loop's own draw)
constexpr uint64_t kInstanced = 0x84c324d0;  // shape_item_create_b 0x8051df30; +0x58 draw_occlusion_gated_b 0x800955a0
constexpr uint64_t kNamed = 0x84c29760;      // f_80df0710 (0x98 bytes, +0x88 owner, +0x90 a name); +0x58 draw_shape
                                             // 0x8008f8e0 (not ported here)
}  // namespace ShapeItemVtable

/// The instance set's vtable ([g_84cb5f60] + 0x10)
constexpr uint64_t kInstanceSetVtable = 0x84c324b0;

/// The instance set's rows at creation: the 3x4 identity at g_84c9dee0 -> 0x83f04fc4
constexpr float kIdentityRows[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

constexpr uint64_t kInstanceSetSize = 0xa0;
constexpr uint64_t kInstanceSize = 0x98;
constexpr uint64_t kInstanceViewRecordSize = 0x10;
constexpr uint64_t kShapeItemSize = 0x88;
constexpr uint64_t kShapeItemAlign = 0x40;
constexpr uint64_t kOcclusionQuerySize = 0x38;

// ---- the allocation context ---------------------------------------------------------------------------------------

/// The allocation context (model_unit_init's x2, vfunc +0x20's x2): only +8 is read here
struct AllocContext {
    Allocator* allocator = nullptr;   // +0x08: null: the thread's default heap (heap_thread_allocator)
};

// ---- the bfres shape and its resource -----------------------------------------------------------------------------

/// A LOD mesh of the FSHP (ShapeFile::lods + 0x38·L)
struct ShapeLodMesh {
    uint32_t primitive = 0;       // +0x24: nn::gfx PrimitiveTopology (kTriangleList, I)
    uint32_t unk_2c = 0;          // +0x2c: compared with 3 x the setup's +0x190 (I: the LOD's index count)
    uint16_t submesh_count = 0;   // +0x34
    static constexpr uint32_t kTriangleList = 3;
};

struct ShapeResourceObject;

/// Bits of ShapeFile::flags (+0x04)
namespace ShapeFileFlag {
constexpr uint8_t kLod0RunsOnly = 1u << 2;   // the per-view run buffer is sized from LOD 0 only (meaning unknown)
}  // namespace ShapeFileFlag

/// The FSHP's vertex file ([FSHP+0x10], I: the bfres FVTX)
struct ShapeVertexFile {
    uint8_t skin_count = 0;                       // +0x54: I: the FVTX's vertex skin count (model_instance_setup
                                                  //   takes the maximum over the shapes: instance_setup_user_data.h)
};

/// The shape's bfres FSHP ([entry+0]; also [SR+8])
struct ShapeFile {
    uint8_t flags = 0;                            // +0x04: see ShapeFileFlag
    const ShapeVertexFile* vertex = nullptr;      // +0x10
    const ShapeLodMesh* lods = nullptr;           // +0x18: lod_count meshes
    const ShapeResourceObject* resource = nullptr;// +0x48: SR
    uint16_t index = 0;                           // +0x50: the shape's own index in the model (read through SR+8)
    uint16_t material_index = 0;                  // +0x52
    uint8_t skinned = 0;                          // +0x5a: != 0: skinned
    uint8_t lod_count = 0;                        // +0x5b
};

/// SR, the shape resource ([FSHP+0x48], stored at SI+0x68)
struct ShapeResourceObject {
    const ShapeFile* fshp = nullptr;              // +0x08: the FSHP that owns SR (its index decides who gets an item)
    const char* name = nullptr;                   // +0x680: the shape's name ("<mesh>__<material>")
    uint32_t name_hash = 0;                       // +0x68c: the name's hash (model_instance_setup's scene overrides)
    uint8_t lod_limit = 0;                        // +0x69c: into SI+0x1e bits 4..7 (model_unit_init)
    uint32_t unk_6a8 = 0;                         // +0x6a8: its low half into SI+0x1c (meaning unknown)
};

/// A shape entry of the unit ([unit+0x100] + 0x70·k)
struct UnitShapeEntry {
    const ShapeFile* shape = nullptr;             // +0x00
    uint8_t path_bit_2 = 0;                       // +0x0d: != 0: SI+0x54 bit 2 (meaning unknown)
};

/// A per-shape copy record of the unit ([unit+0x160] + 0x10·k)
struct UnitCopyRecord {
    uint8_t copy_mask = 0;                        // +0x08: the low `copy count` bits set
};

/// A material resource ([[material+0]+0x88]: what the options and the binding query read)
struct MaterialResource;

/// [material+0]: the object holding the material resource
struct MaterialResourceHolder {
    const MaterialResource* option_source = nullptr;     // +0x88: the material's option source
};

/// A material of the unit ([unit+0x108] + 0x80·m, or [[unit+0x110] + 8·m])
struct UnitMaterial {
    const MaterialResourceHolder* resource = nullptr;    // +0x00
};

/// The record of a material set entry ([[unit+0x38]] + 0x78·i)
struct MaterialSetRecord {
    uint8_t flags = 0;                            // +0x74: bit 0 set by the setup (kDirty, meaning unknown)
    static constexpr uint8_t kDirty = 1u << 0;
};

/// The unit's material set ([unit+0x38]); the same set is reached through [SI+8]+0x38
struct MaterialSet {
    MaterialSetRecord* records = nullptr;         // +0x00
    uint8_t record_count = 0;                     // +0x20
    uint16_t flags_2a = 0;                        // +0x2a: bit 2 read by model_probe_point_update (component +0x128
                                                  //   bit 24; meaning U)
};

// ---- the instance set ---------------------------------------------------------------------------------------------

/// An instance set view record ([X+0x38] + 0x10·v)
struct InstanceSetViewRecord {
    uint32_t unk_0 = 0;                           // +0x00: 0 at creation
    uint64_t unk_8 = 0;                           // +0x08: 0 at creation
};

/// Bits of InstanceSetObject::flags (+0x70) the setup writes (render::InstanceSetFlag names the cull's)
namespace InstanceSetSetupFlag {
constexpr uint8_t kStorage = 1u << 2;             // set when the instances were allocated here (meaning unknown)
constexpr uint8_t kUnk3 = 1u << 3;                // set with kPendingDone cleared after each instance (meaning unknown)
constexpr uint8_t kPendingDone = 0x30;            // bits 4..5 (render::InstanceSetFlag kPendingBit, kDoneBit)
}  // namespace InstanceSetSetupFlag

/// X, the instance set ([unit+0x48], 0xa0 bytes)
struct InstanceSetObject {
    uint64_t vtable = 0;                          // +0x00: kInstanceSetVtable
    ModelUnitSetup* model = nullptr;              // +0x08
    InstanceObject** instances = nullptr;         // +0x10: instance pointers (after the storage when made here)
    uint8_t* storage = nullptr;                   // +0x18: the instances, kInstanceSize each
    uint16_t capacity = 0;                        // +0x20
    uint16_t count = 0;                           // +0x22
    uint16_t live_end = 0;                        // +0x24
    uint16_t live_end_next = 0;                   // +0x26
    uint16_t live_count = 0;                      // +0x28
    uint32_t view_record_count = 0;               // +0x30
    InstanceSetViewRecord* view_records = nullptr;// +0x38
    float rows[12] = {};                          // +0x40..+0x6f
    uint8_t flags = 0;                            // +0x70: see InstanceSetSetupFlag
    float box_min[3] = {};                        // +0x74
    float box_max[3] = {};                        // +0x80
    float sphere[4] = {};                         // +0x8c
};

/// Bits of InstancingBlock::flags (+0x04)
namespace InstancingFlag {
constexpr uint8_t kAllocate = 1u << 0;            // with count >= 1: allocate `count` instances now
}  // namespace InstancingFlag

/// The instancing block ([init record + 0x20]; the three callers that pass one write count 0, flags 0)
struct InstancingBlock {
    int32_t count = 0;                            // +0x00
    uint8_t flags = 0;                            // +0x04: see InstancingFlag
    uint8_t unk_6 = 0;                            // +0x06: into the instance array's parameters +0xa
};

/// The parameters instance_array_init 0x80827830 takes (x2, at sp in f_8050f320)
struct InstanceArrayParams {
    int32_t view_count = 0;                       // +0x00: the model's vfunc +0x228
    uint32_t copy_count = 0;                      // +0x04: h[unit+0x14] bits 2..3, 1 without a unit
    uint8_t unk_8 = 0;                            // +0x08: 0
    uint8_t unk_9 = 0;                            // +0x09: not written by the engine (stack contents; 0 here)
    uint8_t unk_a = 0;                            // +0x0a: InstancingBlock::unk_6
};

/// The scoped frame heap f_8050f320 builds at sp (f_835ae5c0 initialises the heap at +0x10, f_80827470 ends it)
struct ScopedFrameHeap {
    uint64_t key = 0;                             // +0x00: the model's vfunc +0x28
    uint64_t heap_vtable = 0;                     // +0x10: [g_84cb5cf0] + 0x10
    uint8_t* base = nullptr;                      // +0x18: the heap's memory (0 until initialised)
    uint64_t unk_20 = 0, unk_28 = 0;              // +0x20, +0x28: 0
};

// ---- the init record ----------------------------------------------------------------------------------------------

/// [[[bfres model+0x60]+8]: the model file's settings block (only +0x2ac read here)
struct ModelFileSettings {
    uint8_t flags_2ac = 0;                        // +0x2ac: bit 1 -> UnitFlag::kModelFlag2ac (meaning unknown)
    static constexpr uint8_t kFlag2acBit1 = 1u << 1;
};
/// A user data entry of the model resource (0x40 bytes; I: the bfres ResUserData)
struct ModelUserData {
    const void* unk_0 = nullptr;                  // +0x00: not read here (I: the name)
    const int32_t* values = nullptr;              // +0x08: the values as 32-bit words (ints or floats)
    int32_t count = 0;                            // +0x10
    uint8_t unk_14[0x2c] = {};                    // +0x14..+0x3f: not read here
};
static_assert(sizeof(ModelUserData) == 0x40);     // the engine's stride (lsl #6)

struct ResDic;

/// [[bfres model+0x60]+0x10]: the model resource (only its user data read here)
struct ModelResFile {
    const ModelUserData* user_data = nullptr;     // +0x50: indexed by the dictionary index - 1
    const ResDic* user_data_dic = nullptr;        // +0x58: the user data names (null: none)
};

/// [bfres model+0x60]
struct ModelFileInfo {
    const ModelFileSettings* settings = nullptr;  // +0x08
    const ModelResFile* res = nullptr;            // +0x10
    const char* name = nullptr;                   // +0x3d0: the model's name ("Land_TempleOfTime_Inside_A_01", ...)
    uint32_t name_hash = 0;                       // +0x3dc: the name's hash (model_instance_setup's scene overrides)
};
/// The bfres model (init record +0)
struct ModelFile {
    const ModelFileInfo* info = nullptr;          // +0x60
};

/// model_unit_init's x1 (the fields this setup reads)
struct ModelInitRecord {
    const ModelFile* bfres_model = nullptr;       // +0x00: the bfres model
    int32_t copy_count = -1;                      // +0x0c: != -1: into h[unit+0x14] bits 2..3
    uint8_t view_lists = 0;                       // +0x1a: != 0: SI+0x54 bit 1 and the per-view run lists
    uint8_t unk_1b = 0;                           // +0x1b: == 1: unit +0x2fc bit 13 and SI+0x54 bit 9
    const InstancingBlock* instancing = nullptr;  // +0x20: non-null: the unit's vfunc +0x20 (the instance set)
};

// ---- the model unit -----------------------------------------------------------------------------------------------

/// Bits of ModelUnitSetup::unit_flags (h+0x2fc) the setup writes (the readers name others: bit 7 the world-offset
/// cell split, bit 8 its cell offset; see libs gsys_ModelItems.cpp for every writer found)
namespace UnitFlag {
constexpr uint16_t kCalculator = 1u << 3;         // cleared by model_unit_init, set by model_unit_calculator_set
constexpr uint16_t kModelFlag2ac = 1u << 6;       // [[[bfres model+0x60]+8]+0x2ac] bit 1 (meaning unknown)
constexpr uint16_t kCellOffsetOff = 1u << 7;      // model_instance_setup: no material took the 0x200 record bit
constexpr uint16_t kSubmeshPaths = 1u << 10;      // an item took kSubmeshesA (model_unit_init) or a material record bit 9 (model_instance_setup)
constexpr uint16_t kRecord1b = 1u << 13;          // ModelInitRecord::unk_1b == 1 (meaning unknown)
}  // namespace UnitFlag

/// Bits of ModelUnitSetup::query_flags (h+0x10) the setup writes
namespace UnitQueryFlag {
constexpr uint16_t kViewLists = 1u << 6;          // the per-view run lists were allocated
constexpr uint16_t kOcclusionQuery = 1u << 8;     // some shape item has an occlusion query (+0x80)
}  // namespace UnitQueryFlag

/// Fields of ModelUnitSetup::ring (h+0x14)
namespace UnitRing {
constexpr int kCopyCountShift = 2;                // bits 2..3: the copy count
constexpr uint32_t kCopyCountMask = 3;
constexpr uint32_t kCopyCountField = 0xc;
constexpr int kCopyMaskShift = 4;                 // bits 4..6: the low `copy count` bits
constexpr uint32_t kCopyMaskField = 0x70;
}  // namespace UnitRing

/// The ModelUnit (0x308 bytes; vtable 0x84c28cc8 and the classes built at 0x80df01b4 / 0x809dc9b0)
struct UnitInfoLod;

/// [unit+0x78]
struct ModelInfoHolder {
    UnitInfoLod* info = nullptr;                  // +0x18: Q (f_8051a590 stores it)
};

struct ModelUnitSetup {
    uint16_t query_flags = 0;                     // +0x10: see UnitQueryFlag
    uint16_t unk_12 = 0;                          // +0x12: bit 8 set when kCellOffsetOff changes (meaning unknown)
    uint16_t ring = 0;                            // +0x14: see UnitRing
    uint8_t lod_count = 0;                        // +0x17: I: the model's LOD count (model_instance_setup: info
                                                  //   +0x85 = it - 1; model_lod_table_write's k)
    uint16_t visible_count = 0;                   // +0x24
    uint16_t* visible_shapes = nullptr;           // +0x30
    MaterialSet* material_set = nullptr;          // +0x38
    UnitViewTable* view_tables = nullptr;         // +0x40: one per view, 0x100 bytes each (model/view_param_set.h)
    InstanceSetObject* instance_set = nullptr;    // +0x48
    ModelInfoHolder* info_holder = nullptr;       // +0x78: Q = its +0x18 (model/unit_info_lod.h)
    const ModelFile* model_file = nullptr;        // +0xd8: read as [[+0xd8]+0x60]+0x10 (the user data) and
                                                  //   +0x3d0 / +0x3dc (the scene overrides)
    uint16_t shape_count = 0;                     // +0xf4: the shape entries (model_shape_item_count's default)
    UnitShapeEntry* shape_entries = nullptr;      // +0x100
    UnitMaterial* materials = nullptr;            // +0x108 (used when material_pointers is null)
    UnitMaterial* const* material_pointers = nullptr;   // +0x110
    ShapeItemObject** items = nullptr;            // +0x158: one per shape (model_shape_item_get)
    UnitCopyRecord* copy_records = nullptr;       // +0x160
    float unk_2dc = 0;                            // +0x2dc: 0.1f from model_instance_setup (meaning unknown)
    uint16_t unit_flags = 0;                      // +0x2fc: see UnitFlag
};

// ---- the shape item -----------------------------------------------------------------------------------------------

/// SI+0x54 bits the setup writes (render::PathFlag names the draw path's reading of bits 0, 1, 3..7)
namespace ItemPathFlag {
constexpr uint32_t kSubmeshesA = 1u << 0;         // model_unit_init / model_instance_setup
constexpr uint32_t kViewList = 1u << 1;           // model_unit_init, with ModelInitRecord::view_lists
constexpr uint32_t kEntryBit2 = 1u << 2;          // shape_item_init: UnitShapeEntry::path_bit_2 (meaning unknown)
constexpr uint32_t kSubmeshesB = 1u << 6;         // model_instance_setup
constexpr uint32_t kOccluder = 1u << 7;           // model_instance_setup
constexpr uint32_t kRecord1b = 1u << 9;           // model_unit_init, ModelInitRecord::unk_1b == 1 (meaning unknown)
constexpr uint32_t kOccluderSubmeshes = kSubmeshesA | kSubmeshesB | kOccluder;   // 0xc1
}  // namespace ItemPathFlag

/// The pass state a replaced item hands to its successor (f_8051dba0's x2, 0x13 bytes on the caller's stack)
struct ShapeItemCarry {
    uint8_t has_old = 0;                          // +0x00: 1 when an item was replaced
    uint16_t unk_22 = 0;                          // +0x02: the old item's +0x22
    uint8_t pass_slot[15] = {};                   // +0x04..+0x12: the old item's +0x2c..+0x3a (unwritten otherwise)
};

/// One per-view list of SI+0x78 (0x18 each): +0 the view's run buffer
struct ItemViewList {
    uint8_t* runs = nullptr;                      // +0x00
};

constexpr uint64_t kItemViewListStride = 0x18;

/// SI, the shape item (0x88 bytes; the kNamed class 0x98)
struct ShapeItemObject {
    uint64_t vtable = 0;                          // +0x00: ShapeItemVtable
    ModelUnitSetup* model = nullptr;              // +0x08
    uint32_t unk_10 = 0;                          // +0x10 (cleared with +0x14 / +0x16 as one 8-byte store)
    uint16_t view_param_mask = 0;                 // +0x14: view 0's UnitViewTable::param_mask (f_80c55150)
    uint16_t view_param_mask_any = 0;             // +0x16: the OR of every view's param_mask (two views or more)
    uint16_t shape_index = 0;                     // +0x18
    uint16_t material_index = 0;                  // +0x1a
    uint16_t unk_1c = 0;                          // +0x1c: 0xffff, then SR+0x6a8's low half
    uint16_t lod_limit_bits = 0;                  // +0x1e: bits 4..7 the LOD limit (kLodLimitShift)
    uint8_t address_hash = 0;                     // +0x20: ~crc32(~0, the item's address)
    uint16_t unk_22 = 0;                          // +0x22: 0x4000, or the replaced item's
    uint32_t unk_24 = 0, unk_28 = 0;              // +0x24..+0x2b
    uint8_t pass_slot[15] = {};                   // +0x2c..+0x3a
    uint32_t path_flags = 0;                      // +0x54: see ItemPathFlag
    uint8_t unk_57 = 0;                           // +0x57: cleared by the creators (stur wzr +0x57), no other use here
    uint8_t unk_58 = 0, flags_59 = 0, unk_5a = 0; // +0x58..+0x5a (0x57..0x5a cleared as one word)
    uint16_t instance_count = 0;                  // +0x5c: 1
    uint8_t unk_5e = 0;                           // +0x5e
    uint8_t entry_stride = 0;                     // +0x5f
    uint8_t* entries = nullptr;                   // +0x60
    const ShapeResourceObject* shape = nullptr;   // +0x68: SR
    const MaterialResource* binding_query_arg = nullptr;   // +0x70: [[material]+0x88]
    ItemViewList* view_lists = nullptr;           // +0x78: one per view, 0x18 bytes each (f_8051d980 allocates)
    OcclusionQuery* occlusion_query = nullptr;    // +0x80 (the creators clear it as stur +0x7e and strh +0x86)
    static constexpr int kLodLimitShift = 4;
    static constexpr uint32_t kLodLimitField = 0xf0;
    static constexpr uint16_t kUnk22Initial = 0x4000;
    static constexpr uint16_t kUnk1cInitial = 0xffff;
    static constexpr uint16_t kLodLimitInitial = 0x110;
};

constexpr uint64_t kSubmeshRunSize = 6;

}  // namespace hr::port::model
