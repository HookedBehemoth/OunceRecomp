// Verified against 0x800955a0 .. 0x80099440 by line on 2026-11-27: 0 deviations fixed
//
// The structs and constants draw_occlusion_gated_b 0x800955a0 (render/occlusion_gated_draw.h) reads beyond
// render/job_record_types.h: the drawer table and its index bits, the extra fields of the recorder's context and of the
// shape resource, the instance's uniform object (agl::UniformBlock / ShaderStorageBlock, I) with its location word,
// and the occlusion query block of an instance. Each struct mirrors one engine object, the engine offset in each
// field's trailing comment; unk_<off> fields are known only by the use cited (rule C).
//
// Owners: the drawer table: file (the image at 0x84c304a0). The context fields: the recorder (render_job_record's
// setup, not ported: game logic from captures) and this function (the conditional render state). The uniform objects
// and the query blocks: game logic (their owners write and flip them each frame; docs/direct/uniform-rings.md). The
// shape resource's LOD count: file + load (shape_material_list_driver, libs gsys::BuildShapeMaterialSlotTable).
#pragma once

#include <cstdint>

#include "port/render/job_record_types.h"

namespace hr::port::render {

// ---- the drawer table 0x84c304a0 ----------------------------------------------------------------------------------

/// An entry of the drawer table: an Itanium pointer to member function of the instance set (16 bytes)
struct DrawerEntry {
    uint64_t function = 0;   // +0x00: the function's guest address (or, with kVirtual, its vtable offset)
    int64_t adjust = 0;      // +0x08: bit 0 kVirtual; adjust >> 1 (signed) is added to the instance set's address
    static constexpr int64_t kVirtual = 1;
};

constexpr uint64_t kDrawerTableAddress = 0x84c304a0;   // adrp + add at 0x8009565c
constexpr uint32_t kDrawerTableEntries = 512;          // 9 index bits; every adjust word is 0 (C, the image)

/// Bits of the drawer index (0x800955c4..0x80095658). Named by their source; what each changes in the drawers is
/// known only for the three entries the function inlines (rule C).
namespace DrawerIndex {
constexpr uint32_t kStoredList = 1u << 0;       // (path_flags & draw_flags) PathFlag::kStoredList
constexpr uint32_t kGateA = 1u << 1;            // (path_flags & draw_flags) PathFlag::kGateA
constexpr uint32_t kContextBit8 = 1u << 2;      // DrawContext::flags bit 8 (InstanceContextFlag::kIndexBit2Bit)
constexpr uint32_t kPrecompiledList = 1u << 3;  // InstanceContextFlag::kPrecompiledBit and LOD 0's list is valid
constexpr uint32_t kPathBit9 = 1u << 4;         // (path_flags & draw_flags) bit 9 (kPathBit9 below)
constexpr uint32_t kPassQueueBit0 = 1u << 5;    // RenderPass::queue_flags bit 0 (PassQueueFlag::kForceMaskQueue)
constexpr uint32_t kMaskSel20 = 1u << 6;        // ContextFlag::kMaskSel20 (DrawContext::flags bit 17)
constexpr uint32_t kMaskSel40 = 1u << 7;        // ContextFlag::kMaskSel40 (bit 16)
constexpr uint32_t kMaskSel80 = 1u << 8;        // ContextFlag::kMaskSel80 (bit 18)

constexpr int kContextBit8Shift = 6;            // flags >> 6 & 4: bit 8 into bit 2
constexpr int kMaskSel20Shift = 11;             // flags >> 11 & 0x40: bit 17 into bit 6
constexpr int kMaskSel40Shift = 9;              // flags >> 9 & 0x80: bit 16 into bit 7
constexpr int kMaskSel80Shift = 10;             // flags >> 10 & 0x100: bit 18 into bit 8
constexpr int kPassQueueBit = 5;                // queue_flags bit 0 into bit 5 (bfi)
constexpr int kPrecompiledShift = 3;            // the list's kValid into bit 3 (ubfiz)

/// The three entries whose drawers the function inlines (each the only entry naming its function)
constexpr uint32_t kListLoop = kContextBit8 | kPrecompiledList;                       // 0x00c: 0x80861440
constexpr uint32_t kListLoopQueried = kListLoop | kMaskSel40;                         // 0x08c: 0x807cfa00
constexpr uint32_t kListLoopGated = kListLoop | kMaskSel20 | kMaskSel80;              // 0x14c: 0x808ef6b0
}  // namespace DrawerIndex

/// The path bit the index takes into DrawerIndex::kPathBit9 (meaning unknown; not in PathFlag)
constexpr uint32_t kPathBit9 = 1u << 9;

/// The drawers the function inlines, compared by address (image constants: adrp + add)
constexpr uint64_t kDrawVisibleListLoop = 0x80861440;        // draw_visible_list_loop, entry 0x00c (0x80095f40)
constexpr uint64_t kDrawVisibleListQueried = 0x807cfa00;     // entry 0x08c (0x80095690): queries each instance
constexpr uint64_t kDrawVisibleListGated = 0x808ef6b0;       // entry 0x14c (0x80095678): renders each instance
                                                             // conditionally on its query, queries it again

// ---- the recorder's context: the fields beyond DrawContext --------------------------------------------------------

/// Bits of DrawContext::flags (+0x5c) the drawer index reads beyond ContextFlag (meaning unknown, rule C)
namespace InstanceContextFlag {
constexpr int kPrecompiledBit = 6;   // with LOD 0's valid precompiled list: DrawerIndex::kPrecompiledList
constexpr int kIndexBit2Bit = 8;     // DrawerIndex::kContextBit8
}  // namespace InstanceContextFlag

/// The program's location words ([[ctx+0xd8]], the binding of the program draw_material_bind bound, I)
struct ProgramLocations {
    uint32_t instance_location = 0;   // +0x20: where the instance's uniform object is bound (see LocationWord)
};

/// [ctx+0xd8] (written by draw_material_bind, I)
struct BoundProgram {
    const ProgramLocations* locations = nullptr;   // +0x00
};

struct QueryReportBlock;

/// The recorder's context with the fields the instanced drawers read and write (the recorder's DrawContext is the
/// same object: ctx = sp+0x108 of render_job_record)
struct InstanceDrawContext : DrawContext {
    uint32_t instance_mask = 0;                        // +0x0c: an instance with VisibleEntry::unk_20 & this (low
                                                       // 16 bits) is skipped; 0 reads as 1 (meaning unknown)
    uint32_t unk_4c = 0;                               // +0x4c: copied to the query block's unk_28 (meaning unknown)
    const QueryReportBlock* conditional_block = nullptr;   // +0xc0: the block of the conditional render set (null:
                                                           // none, render enabled)
    int32_t conditional_index = -1;                    // +0xc8: its report index (-1 with no block)
    const BoundProgram* bound_program = nullptr;       // +0xd8
    static constexpr int32_t kNoConditionalIndex = -1;
};

/// The shape resource with its LOD count (the same object as ShapeResource; ShapeResource lacks the field)
struct InstancedShapeResource : ShapeResource {
    uint8_t lod_count = 0;                             // +0x69c: a LOD at or past it draws nothing
};

/// The default DrawModel::blocks_per_view_function (g_84ca30f8 holds it): model_shape_item_count, h[model+0xf4]
constexpr uint64_t kModelShapeItemCount = 0x80517330;

// ---- the instance's uniform object --------------------------------------------------------------------------------

/// The vtable of an instance's uniform object (guest code addresses)
struct UniformObjectVtable {
    uint64_t alignment = 0;   // +0x28: the block alignment (ubo_alignment_get / ssb_alignment_get, else virtual)
    uint64_t bind = 0;        // +0x50: binds an address range at a stage and slot (the two below, else virtual)
};

/// The functions the code compares the vtable slots with (the globals hold them: g_84cb56e0, g_84cb4fa8 for the
/// alignment, g_84cb56e8, g_84cb4fb8 for the bind; the code also compares with the adr / adrp constants)
constexpr uint64_t kUboAlignmentGet = 0x8002a580;   // agl::UniformBlock's: returns 0x100
constexpr uint64_t kSsbAlignmentGet = 0x80365940;   // agl::ShaderStorageBlock's: returns +0x88
constexpr uint64_t kUniformBlockBind = 0x8353e5d0;  // inlined as nvnCommandBufferBindUniformBuffer
constexpr uint64_t kStorageBlockBind = 0x834bc160;  // inlined as nvnCommandBufferBindStorageBuffer
constexpr uint32_t kUboAlignment = 0x100;

/// An instance's uniform object (VisibleEntry::unk_00; docs/direct/uniform-rings.md "Object blocks")
struct UniformObject {
    const UniformObjectVtable* vtable = nullptr;   // +0x00
    uint32_t size = 0;                             // +0x40: one member's size (padded to the alignment)
    uint16_t element_count = 0;                    // +0x48: members per copy
    uint8_t copies = 0;                            // +0x4a: low nibble the copy count, high nibble the current copy
    uint64_t base_address = 0;                     // +0x80: the block's GPU address
    uint32_t storage_alignment = 0;                // +0x88: ssb_alignment_get's result
    static constexpr int kCurrentCopyShift = 4;
};

/// The engine's shader stage numbers the binds pass (NVN's ShaderStage: 0..5 vertex, fragment, geometry, the two
/// tessellation stages, compute; 6 and 7 the task and mesh stages, I; 8 unknown, U)
enum class ShaderStage : int32_t {
    kVertex = 0,
    kFragment = 1,
    kGeometry = 2,
    kCompute = 5,
    kTask = 6,
    kMesh = 7,
    kStage8 = 8,
};

/// The location word (ProgramLocations::instance_location): bytes b0 (bits 0..7), b1, b2 the slots, b3 the mode.
/// A slot byte 0xff binds nothing there; the slots are passed sign-extended.
namespace LocationWord {
constexpr uint32_t kNone = 0xffffffffu;        // all four bytes 0xff: no bind at all
constexpr uint32_t kNoSlot = 0xff;
constexpr int kSlot1Shift = 8;                 // b1
constexpr int kSlot2Shift = 16;                // b2
constexpr int kModeShift = 24;                 // b3
constexpr int kModeHighShift = 25;             // W >> 25 >= kModeHigh: b3 is 0xfe or 0xff
constexpr uint32_t kModeHigh = 0x7f;
}  // namespace LocationWord

/// The mode byte b3 and the stages each mode binds (0x80095b7c..: the order is the code's)
enum class LocationMode : uint8_t {
    kGraphics = 0xff,    // b0 -> vertex, b2 -> fragment, b1 -> geometry
    kMesh = 0xfe,        // b2 -> fragment, b0 -> task, b1 -> mesh (I: the stage names)
    kAllStages = 0xfb,   // b0 -> vertex, fragment, geometry, compute, task, mesh
    kCompute = 0xfd,     // b0 -> compute
    kStage8 = 0xfc,      // b0 -> stage 8
};

// ---- the instance's occlusion query block -------------------------------------------------------------------------

/// An instance's query block (VisibleEntry::query_block; the same object as cull::QueryBlock, cull/visible_list.h,
/// and the layout of ViewBlockList, I): 32-byte report slots in the buffer, a flag byte per slot
struct QueryReportBlock {
    uint16_t slots_per_row = 0;   // +0x0c
    uint8_t row = 0;              // +0x0f: the block's slots start at slots_per_row · row
    uint32_t flag_count = 0;      // +0x18: an index at or past it marks flag 0
    uint8_t* slot_flags = nullptr;   // +0x20: |= kSlotIssued when a report is written
    uint32_t unk_28 = 0;          // +0x28: written: InstanceDrawContext::unk_4c (meaning unknown)
    uint64_t buffer = 0;          // +0x50: the report buffer's handle (block_buffer_gpu_address takes &buffer)
    static constexpr uint8_t kSlotIssued = 1;
};

constexpr int kReportShift = 5;   // a report slot is 32 bytes

/// NVN's counter type and conditional render mode the queries use (the immediates; I: samples passed, render if the
/// report is not zero)
constexpr uint32_t kCounterSamplesPassed = 1;
constexpr uint32_t kConditionalRenderMode = 1;
constexpr uint32_t kRenderEnable = 1;

}  // namespace hr::port::render
