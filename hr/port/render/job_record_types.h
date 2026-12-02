// Verified against 0x80084de0 .. 0x800894f4 (the fields the draw path reads) by line on 2026-11-27: 1 deviation fixed
//   (on the literal form, hr/port/rjr_types.h; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   1 change: ShapeItem gains binding_query_arg ([SI+0x70], occl_binding_query's second argument). Not checked here
//   (outside the ranges): PassView::occluder's copy into DrawContext::occluder (0x80085724), PassKey pass_byte /
//   pass_flags / unk_28 / slot_override / state_class_mask, RenderPass::view_slot -> DrawContext::view_slot.
//
// The structs render_job_record 0x80084de0 reads on its draw path: the draw queue and its records, the pass key and
// the render pass with its views, the shape item and its model and shape resource, and the recorder's draw context.
// Each struct mirrors one engine object, the engine offset in each field's trailing comment; a field named unk_<off>
// is one whose meaning is not known beyond the use cited. docs/graphics/injection.md "Step 1".."Step 4" is the prose
// of the queue, the pass key, the items and the shape item.
//
// Owners: the queue, the pass key, the pass and its views: game logic (the frame's render jobs; writers of most
// fields unknown). The records and the shape item: port (cull_cpu_shapes, hr/port/ccs_shapes.cpp; the shape item's
// setup draw_binding_entries_init 0x80521a70, model/unit_draw.h). The shape resource: file + load
// (shape_material_list_driver 0x80443000, libs gsys::BuildShapeMaterialSlotTable). The meshes, runs, boxes: draw/types.h.
#pragma once

#include <cstdint>

#include "port/draw/types.h"

namespace hr::port::render {

using draw::BoxOccluder;
using draw::CullVolume;
using draw::Fshp;
using draw::LodMesh;
using draw::ShapeEntry;
using draw::SubmeshRun;

struct ShapeItem;

// ---- the path flags: ShapeItem::path_flags (+0x54) and the job's draw flags share one bit space ---------------------

/// The draw path is chosen from path_flags & draw_flags (render_job_record 0x800875ac). Bit meanings are named by what
/// the path choice does with them; bits 0 and 6 ask for a per-submesh path, their exact meaning is unknown (rule C).
namespace PathFlag {
constexpr uint32_t kSubmeshesA = 1u << 0;        // with kSubmeshesB: a per-submesh path (meaning unknown)
constexpr int kViewListBit = 1;
constexpr uint32_t kViewList = 1u << kViewListBit;          // draw the item's per-view submesh list when its LOD matches
constexpr int kGateABit = 3;
constexpr uint32_t kGateA = 1u << kGateABit;     // occl_gating_a decides whether the item draws
constexpr int kStoredListBit = 4;
constexpr uint32_t kStoredList = 1u << kStoredListBit;   // occl_gating_c, then the LOD list's stored triangle count
constexpr int kGateBBit = 5;
constexpr uint32_t kGateB = 1u << kGateBBit;     // occl_gating_b begins a query (its result is not read)
constexpr uint32_t kSubmeshesB = 1u << 6;        // with kSubmeshesA: a per-submesh path (meaning unknown)
constexpr int kOccluderBit = 7;
constexpr uint32_t kOccluder = 1u << kOccluderBit;   // test the submeshes against the view's occluder
/// Any of these: not the whole mesh in one draw (0x800875bc)
constexpr uint32_t kNotWholeMesh = kSubmeshesA | kStoredList | kSubmeshesB;
/// Neither: nothing drawn (0x80087714)
constexpr uint32_t kPerSubmesh = kSubmeshesA | kSubmeshesB;
/// The draw flags of a job with the pass word's kOccluderOnly bit, else of any other job (0x80085bb8)
constexpr uint32_t kOccluderOnlyJob = kOccluder;
constexpr uint32_t kFullJob = kOccluder | kSubmeshesB | kSubmeshesA;
/// The gate bits draw_binding_entries_init sets when the binding query succeeds (0x80521e0c)
constexpr uint32_t kGates = kGateA | kStoredList;
}  // namespace PathFlag

// ---- the queue --------------------------------------------------------------------------------------------------

/// A record of the queue (0x18; cull_cpu_shapes' record). Only +8, +0xe, +0x10 are read here.
struct QueueRecord {
    uint64_t sort_key = 0;            // +0x00: not read by render_job_record (the 0x40 clone's loads)
    uint32_t pass_mask = 0;           // +0x08: the passes the record draws in (& PassKey::item_mask)
    uint16_t unk_0c = 0;              // +0x0c
    uint16_t state = 0;               // +0x0e: see RecordState
    const ShapeItem* item = nullptr;  // +0x10
};

/// Bits of QueueRecord::state
namespace RecordState {
constexpr uint32_t kClassMask = 0xf;      // bits 0..3: the state class
constexpr int kGroupBit = 4;              // the state group (0 or 1)
constexpr int kLodShift = 6;              // bits 6..9: the LOD L
constexpr uint32_t kLodMask = 0xf;
constexpr int kClassAdjustBit = 10;       // with the class mask: the class takes the context's adjust bit
}  // namespace RecordState

/// The state class the record loop compares (DrawContext::state_class, low byte)
namespace StateClass {
constexpr uint32_t kAdjust = 0x40;                // set from DrawContext::flags bit 19 (kClassAdjustShift below)
constexpr int kAdjustShift = 13;                  // flags >> 13 & kAdjust: bit 19 into bit 6
constexpr uint32_t kUnadjusted = 0xffffff80u;     // or-ed in when the record has no kClassAdjustBit (meaning unknown)
}  // namespace StateClass

/// Bits of DrawQueue::flags
namespace QueueFlag {
constexpr uint8_t kMaskQueue = 1u << 0;   // the job mask's kQueue when the pass does not force it; set by
                                          // draw_queue_finish when a record's sort key has top bits 10
constexpr uint8_t kAnyKeyTop00 = 1u << 1; // draw_queue_finish: a record's sort key has top bits 00
constexpr uint8_t kKeyBit45 = 1u << 5;    // draw_queue_finish sets sort key bit 45 by the item's bit (game state)
}  // namespace QueueFlag

/// The draw queue (x0)
struct DrawQueue {
    uint8_t flags = 0;                               // +0x08: see QueueFlag
    const QueueRecord* const* records = nullptr;     // +0x20: sorted, queue order is the draw order
    int32_t record_count = 0;                        // +0x2c
};

/// x5: the job's chunk of the queue
struct QueueRange {
    int32_t start = 0;        // +0x00
    int32_t count = 0;        // +0x04: kToEnd: up to DrawQueue::record_count
    static constexpr int32_t kToEnd = -1;
};

// ---- the pass -----------------------------------------------------------------------------------------------------

/// A view of the pass (0x480 bytes, RenderPass::views + 0x480·i)
struct PassView {
    const BoxOccluder* occluder = nullptr;      // +0x2d0: the occluder (taken when RenderPass::flags bit 4)
    int32_t occluder_index_threshold = 0;       // +0x2e8: a submesh with fewer indices skips the occluder test
    const CullVolume* cull_volume = nullptr;    // +0x2f0: &view+0x2f0, the cull volume
    uint8_t flags = 0;                          // +0x46a: bit 2 into the pass word's bit 6; bit 0 set by the recorder
};

/// Bits of RenderPass::flags (+0xc). Bits 1, 3 are read outside the draw path; bit 4 takes the view's occluder.
namespace PassFlag {
constexpr int kNoDrawFlagsBit = 5;   // the job's draw flags are 0
constexpr int kMaskSelectBit = 6;    // with the pass word's kMaskSel20 / kMaskSel40 (meaning unknown)
constexpr int kMaskSelect80Bit = 7;  // with the pass word's kMaskSel80 (meaning unknown)
}  // namespace PassFlag

/// Bits of RenderPass::queue_flags (+0xa)
namespace PassQueueFlag {
constexpr uint8_t kForceMaskQueue = 1u << 0;   // the job mask's kQueue regardless of the queue
// bit 2: DrawContext::flags bits 2..6 stay clear (outside the draw path)
}  // namespace PassQueueFlag

/// The render pass (x4)
struct RenderPass {
    uint8_t view_slot = 0;          // +0x08: DrawContext::view_slot (the per-view lists and blocks)
    uint8_t unk_09 = 0;             // +0x09
    uint8_t queue_flags = 0;        // +0x0a: see PassQueueFlag
    int8_t main_view_index = 0;     // +0x0b: compared (signed) with DrawContext::view_index: PathFlag::kViewList
    uint16_t flags = 0;             // +0x0c: see PassFlag
    int8_t first_view = -1;         // +0x0e: the first view seen with the pass word's kFirstView (written)
    uint32_t view_count = 0;        // +0x10
    PassView* views = nullptr;      // +0x18
    float state_a = 0, state_b = 0; // +0x560, +0x564: two state values the recorder sets per job (hooks)
    static constexpr uint8_t kNoFirstView = 0xff;
};

/// The pass word (PassKey::pass_flags, +0x18, as DrawContext::pass_word): the bits the job mask reads. Their meaning
/// is named by their use; unknown beyond it (rule C).
namespace PassWord {
constexpr int kMaskQueueBit = 23;     // the job mask's kQueue (from the pass or the queue)
constexpr int kMaskSel40Bit = 24;     // with PassFlag::kMaskSelectBit: mask 0x40 and context flag 16
constexpr int kMaskSel20Bit = 25;     // with PassFlag::kMaskSelectBit: mask 0x20 and context flag 17
constexpr int kMaskSel80Bit = 26;     // with PassFlag::kMaskSelect80Bit: mask 0x80 and context flag 18
constexpr int kOccluderOnlyBit = 29;  // the draw flags are PathFlag::kOccluderOnlyJob
constexpr int kGateABit = 30;         // the draw flags get PathFlag::kGateA; the first view is recorded
constexpr uint64_t kGateA = 1ull << kGateABit;
constexpr uint64_t kFirstView = 1ull << 31;   // mask bit 1 when the key's view is the pass's first view
constexpr int kMask8Shift = 30;               // bit 33 >> 30: the mask's 8
}  // namespace PassWord

/// The pass key K = the queue's copy of the pass key (0xe0, matched by crc32 at 0x80084e18..)
struct PassKey {
    uint32_t item_mask = 0;             // +0x00: the pass's record mask (& QueueRecord::pass_mask)
    uint32_t pass_byte = 0;             // +0x04: its low byte: DrawContext::pass_byte
    uint32_t view_index = 0;            // +0x08: DrawContext::view_index when != 0xff
    uint32_t unk_0c = 0;                // +0x0c: != kNoUnk0c: job mask 4 (meaning unknown)
    uint64_t pass_flags = 0;            // +0x18: see PassWord
    uint32_t unk_28 = 0;                // +0x28: DrawContext::unk_61
    uint32_t slot_override = 0;         // +0x30: DrawContext::slot_override (0xff: none)
    uint32_t state_class_mask = 0;      // +0x4c: DrawContext::state_class_mask
    uint64_t mask_function = 0;         // +0x50: the function [[K+0x50]]+0x10 (guest address)
    uint32_t job_hint_mode = 0;         // +0xbc: the job entries' cost hint (render/pass_jobs.h JobHintMode)
    static constexpr uint32_t kNoUnk0c = 0xffff;
};

// ---- the shape resource -------------------------------------------------------------------------------------------

/// The precompiled draw list of a LOD (ShapeResource::lod_draw_lists + 0x270·L)
struct LodDrawList {
    uint64_t command_list = 0;      // +0x50: the command list handle
    uint8_t flags = 0;              // +0x58: kValid
    int32_t triangle_count = 0;     // +0x268
    static constexpr uint8_t kValid = 1u << 0;
};

/// How the shape's whole mesh is drawn (ShapeResource::mesh_kind)
enum class MeshKind : uint8_t {
    kIndexed = 0,           // draw_mesh_submesh_range over the LOD mesh
    kMeshTasks = 1,         // mesh tasks, mesh_task_count of them
    kMeshTaskGroups = 2,    // mesh tasks, (mesh_task_count + 31) / 32 of them
};

/// SR, the shape resource ([SI+0x68])
struct ShapeResource {
    const Fshp* fshp = nullptr;                    // +0x08
    const LodDrawList* lod_draw_lists = nullptr;   // +0x638
    uint8_t geometry_mode = 0;                     // +0x69e: see GeometryMode
    MeshKind mesh_kind = MeshKind::kIndexed;       // +0x69f
    uint32_t mesh_task_count = 0;                  // +0x6a4
};

/// ShapeResource::geometry_mode values the record loop tests (others: meaning unknown)
namespace GeometryMode {
constexpr uint8_t kMode1 = 1;   // sets DrawContext flag kGeometryMode1 (meaning unknown)
}  // namespace GeometryMode

/// A slot u of SR (0x40 bytes at SR + 0x40u; the fields used here)
struct ShapeSlot {
    uint64_t program = 0;                    // +0x18: the slot's g3d program (0: the slot is empty)
    uint64_t program_object = 0;             // +0x20: the program object draw_material_bind binds
    const uint8_t* render_state = nullptr;   // +0x28: the render state (its byte +0x58 read: RenderStateFlag)
    uint8_t owner_slot = 0;                  // +0x3d: the slot that owns this slot's program
};

constexpr int kShapeSlotCount = 23;          // 0x5c0 / 0x40 (0x80444454), 0x17 (0x80521c50)
constexpr int kRenderStateFlagsOffset = 0x58;
namespace RenderStateFlag {
constexpr int kItemFlagBit = 1;              // sets the item's byte +0x59 bit 2 (meaning unknown)
}  // namespace RenderStateFlag

// ---- the model and its per-view blocks ----------------------------------------------------------------------------

/// X, the model's per-view block list ([[M+0x40] + 0x100·view_slot + 0x68])
struct ViewBlockList {
    uint16_t unk_0c = 0;            // +0x0c: times unk_0f, the base of the block index (meaning unknown)
    uint8_t unk_0f = 0;             // +0x0f
    uint32_t dirty_count = 0;       // +0x18: the dirty byte count
    uint8_t* dirty = nullptr;       // +0x20: the dirty bytes (written: |= kDirty)
    uint32_t unk_28 = 0;            // +0x28: written by the 0x80 record loop: the context's +0x4c (meaning unknown)
    uint64_t buffer = 0;            // +0x50: the handle block_buffer_gpu_address takes (&X+0x50)
    static constexpr uint8_t kDirty = 1;
};

/// M = [SI+8], the item's model
struct DrawModel {
    ViewBlockList* const* view_block_lists = nullptr;   // +0x40 (+0x100·v +0x68), indexed by v (null: none)
    uint64_t unk_48 = 0;                     // +0x48: != 0: no block bind (meaning unknown)
    uint64_t blocks_per_view_function = 0;   // +0x1e8 of the vtable: the function (guest address)
    uint16_t blocks_per_view = 0;            // +0xf4: the default function's result
    uint32_t unk_c8 = 0;                     // +0xc8: the result of the function [g_84ca3468] (the 0x80 loop inlines it)
    const uint32_t* view_block_bases = nullptr;   // +0x40 (+0x100·v +0x78), indexed by v: the 0x80 loop's report index base
    const ShapeEntry* shape_entries = nullptr;   // +0x100 (0x70 each)
};

// ---- the shape item -----------------------------------------------------------------------------------------------

/// A per-view submesh list ([SI+0x78] + 0x18·v; cull_cpu_shapes' submesh list, with +8)
struct ViewSubmeshList {
    const SubmeshRun* runs = nullptr;          // +0x00: ended by a run of count 0
    const SubmeshRun* second_runs = nullptr;   // +0x08: null: none; else the runs drawn are the intersection
    int8_t lod = -1;                           // +0x10: the LOD the list is for (signed: 0xff never matches)
};

/// An entry of the item's program table (ShapeItem::entries + entry_stride·e; draw_binding_entries_init 0x80521c78)
struct ProgramEntry {
    uint64_t program = 0;           // +0x00: the slot's g3d program (0: no draw)
    uint64_t program_object = 0;    // +0x08: the program object draw_material_bind binds
};

/// SI, the shape item
struct ShapeItem {
    uint64_t drawer = 0;                  // +0x58 of the vtable: the drawer function (default: record loop's own)
    const DrawModel* model = nullptr;     // +0x08
    uint16_t shape_index = 0;             // +0x18: the shape index in DrawModel::shape_entries
    uint16_t lod_limit_bits = 0;          // +0x1e: bits 4..7 the LOD limit (kLodLimitShift)
    uint8_t pass_slot[15] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};   // +0x2c: pass byte -> slot (identity, 0x80521ccc)
    int8_t slot_entry[23] = {};           // +0x3b: slot -> entry (ShapeResource +0x5d0 + slot, 0x80521b00; kNoEntry: not drawn)
    uint32_t path_flags = 0;              // +0x54: see PathFlag; kGates |= by draw_binding_entries_init 0x80521e10
    uint16_t instance_count = 0;          // +0x5c
    uint8_t entry_stride = 0;             // +0x5f
    const uint8_t* entries = nullptr;     // +0x60: ProgramEntry at entries + entry_stride·e
    const ShapeResource* shape = nullptr; // +0x68
    const void* binding_query_arg = nullptr;   // +0x70: occl_binding_query's second argument (writer unknown)
    const ViewSubmeshList* view_lists = nullptr;   // +0x78
    const void* occlusion_query = nullptr;     // +0x80: the occlusion query object (the gating calls)
    static constexpr int kLodLimitShift = 4;
    static constexpr uint32_t kLodLimitMask = 0xf;
    static constexpr int64_t kNoEntry = -1;
};

// ---- the recorder ---------------------------------------------------------------------------------------------------

/// The command holder a1 (x1): a1+8 is draw_elements_instanced's holder (its +0xd0 = a1+0xd8 the command buffer)
struct JobHolder {
    uint64_t command_buffer = 0;    // +0xd8
};

/// Bits of DrawContext::flags (+0x5c)
namespace ContextFlag {
constexpr int kPrecompiledListsBit = 5;               // the LOD's precompiled list may be called
constexpr uint32_t kGeometryMode1 = 1u << 14;         // the geometry mode last set is GeometryMode::kMode1
constexpr uint32_t kMaskSel40 = 1u << 16;             // the job mask's selects (job_mask_compute)
constexpr uint32_t kMaskSel20 = 1u << 17;
constexpr uint32_t kMaskSel80 = 1u << 18;
constexpr uint32_t kMaskSels = kMaskSel40 | kMaskSel20 | kMaskSel80;
}  // namespace ContextFlag

/// The recorder's draw context ctx = sp+0x108 (draw_material_bind's x0); offsets from ctx
struct DrawContext {
    uint64_t pass_word = 0;              // +0x00: PassKey::pass_flags | 0x8000 / 0x50000 | (view flags & 4) << 4 (0x80085638)
    const RenderPass* pass = nullptr;    // +0x18 (sp+0x120)
    const JobHolder* job = nullptr;      // +0x28 (sp+0x130)
    uint8_t view_slot = 0;               // +0x38: RenderPass::view_slot (0x800856b4)
    uint8_t pass_byte = 0;               // +0x39: PassKey::pass_byte (0x80085654)
    uint8_t geometry_mode = 0;           // +0x3b: the geometry mode last set (0)
    int32_t triangle_count = 0;          // +0x50 (sp+0x158, accumulated)
    int32_t occluder_index_threshold = 0;   // +0x54: PassView::occluder_index_threshold (sp+0x15c; 0 without a view)
    uint8_t state_class = 0xff;          // +0x5a: the state class last set (sp+0x162)
    int8_t state_group = -1;             // +0x5b: the state group last set (sp+0x163)
    uint32_t flags = 0;                  // +0x5c (sp+0x164): see ContextFlag
    uint8_t unk_61 = 0;                  // +0x61: PassKey::unk_28
    uint8_t slot_override = 0xff;        // +0x62: PassKey::slot_override, draw_material_bind's (kNoSlot: none)
    uint8_t view_index = 0xff;           // +0x63: PassKey::view_index (0xff: none)
    uint32_t state_class_mask = 0;       // +0x68 (sp+0x170)
    const BoxOccluder* occluder = nullptr;   // +0xe8 (sp+0x1f0; null: none)
    uint8_t* scratch = nullptr;          // +0x168: the per-core scratch (sp+0x270)
    uint32_t scratch_size = 0;           // +0x170: its free bytes (sp+0x278)
    static constexpr uint32_t kNoSlot = 0xff;
};

}  // namespace hr::port::render
