// Verified against 0x8366d820..0x836a8c6c (entries 0, 1, 2, 3, 4, 6, 7, 16, 17, 24 by line; the per-instance
//   draw's arguments in 10, 34, 36, 64, 128, 160, 256, 288, 292), 0x836a8da0..0x836a8e3c, 0x836a8e40..0x836a8ffc by line
//   on 2026-11-27: 0 deviations fixed. The 507 entries by an independent capstone normalization (branch targets
//   relative, calls abstracted, registers renamed): 62 bodies, one per key (8 stored-list by bits 1, 2, 4; 8 shape LOD,
//   6 LOD list, 5 x 8 per-instance argument sets by bits 1, 2, 4), entry 511 differing only by one trailing udf; every
//   entry's non-common bl target is kInstanceDrawFunctions[instance_draw_key(e)], none for keys 0 and 1; binds 2 with
//   bit 4; occl_gating_a only on stored-list and shape LOD entries with bit 1 (work/re-scratch/p2/verify_inst/).
//
// Translation unit: 0x8366d820..0x836a8efc, one engine region: the 507 instance loops of the drawer table 0x84c304a0
// (0x8366d820..0x836a8c6c, one template instantiated in table order; two small functions follow at 0x836a8c6c and
// 0x836a8c90, not read), the stored list's first-instance setup stored_list_begin 0x836a8da0 and the LOD list draw
// instance_lod_list_draw 0x836a8e40 (the loops' common callees). The per-instance draws 0x836a9000..0x836b7fff that
// follow (62 functions, one more template over the index bits gate / list / selects, I) are not ported: hooks. Likely
// original unit (I): the instanced shape item's drawer class (one template member function per drawer index, the
// table its pointer-to-member array), next to the per-view instance LOD choice 0x836b82e0 (lod/instance_lod).
//
// draw_occlusion_gated_b 0x800955a0 (render/occlusion_gated_draw.h) calls entry e of the table as
// e(X, ctx, SI, lod, mask), X = the model's instance set. The loop walks either X's instances (DrawerIndex::kContextBit8
// clear: every instance with InstanceFlag::kDraw, the context's view-slot bit in Instance::view_mask, no bit of the
// mask in Instance::unk_80, and, with InstanceSetFlag::kSphereTest, its sphere inside the pass view's camera; all of
// them at the call's LOD) or the view's visible list (kContextBit8 set: the entries of the context's view index bit,
// no mask bit in unk_20, each at its own LOD). Before the first drawn instance it binds the material (once: a refusal
// ends the loop with -1); per drawn instance it binds the instance's uniform object (twice with kPathBit9: the
// program's two locations) and draws by the tail the index selects (see InstanceLoopTail). Returns the instances
// drawn (I: the caller tail-calls, the value goes to draw_occlusion_gated_b's caller, which does not read it).
//
// The table map (C: work/re-scratch/p2/inst_drawers/, the table dump and the normalized listings): entry e's function
// for the 507 loops is the e-th of 0x8366d820.. in address order; entry 0x008 is draw_bind_object_ubo 0x800715e0 and
// entry 0x10c draw_precompiled_c 0x80296540 (the same loop, entries 8 and 268, with their callees inlined, C:
// render/draw_bind_object_ubo.h, render/draw_precompiled_c.h); entries 0x00c, 0x08c, 0x14c are the three visible-list
// loops draw_occlusion_gated_b inlines (render/occlusion_gated_draw.h). The 507 loops are 62 distinct bodies after
// register renaming; each body is exactly one key (kStoredList, kGateA, kContextBit8, kPathBit9, and for the
// per-instance draws the callee's argument set), and the bodies of one key differ only by the callee address.
#pragma once

#include <cstdint>

#include "port/cull/instances_view.h"
#include "port/render/job_record.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

// ---- the instance set as the loops read it --------------------------------------------------------------------------

/// [X+8], read for its flags only (meaning of the object unknown; game logic or file, owner unknown)
struct InstanceSetParams {
    uint16_t flags = 0;                       // +0x10: see InstanceSetFlag
};

/// Bits of InstanceSetParams::flags
namespace InstanceSetFlag {
constexpr int kSphereTestBit = 3;             // the instance walk tests each instance's sphere against the camera
}  // namespace InstanceSetFlag

/// X, the model's instance set (the same object as cull::InstanceSet; this view adds the fields the loops read
/// beyond it). draw_count (+0x22) is the instance walk's count; the cull reads +0x24 (cull::InstanceSet::
/// instance_count): how the two counts relate is unknown (U).
struct InstanceDrawSet : cull::InstanceSet {
    const InstanceSetParams* params = nullptr;   // +0x08
    uint16_t draw_count = 0;                     // +0x22: instances[0 .. draw_count) are walked
};

/// The camera record of a pass view the sphere test reads ([[ctx+0x18]+0x18] + 0x480·view_index + 0x60: inside
/// PassView, 0x60 bytes in; the same layout as cull::CubeFaceCamera's; game logic)
struct PassViewCamera {
    float side_planes[4][4] = {};    // +0x08..+0x47: four planes (nx, ny, nz, d), view space (ld4: plane j)
    float view_columns[4][4] = {};   // +0x108..+0x147: the view matrix by columns (x, y, z, translation)
    float near_distance = 0;         // +0x1c8
    float far_distance = 0;          // +0x1cc
};

/// The program's location words with the second one kPathBit9 binds (the same object as ProgramLocations)
struct InstanceProgramLocations : ProgramLocations {
    uint32_t second_location = 0;    // +0x24: the second bind's location (DrawerIndex::kPathBit9)
};

/// The arguments of a per-instance draw (x3.. of the call; which are passed depends on the index bits, see
/// InstanceDrawArgs below; the others are 0 here and not read by the callee, I)
struct InstanceDrawCall {
    uint32_t index = 0;                  // kGateA: the instance's index in the walk (or the visible entry's index)
    uint64_t conditional_block = 0;      // kPassQueueBit0 without kMaskSel20: Instance::unk_90 with
                                         // InstanceFlag::kEntryFrom90, else 0 (VisibleEntry::unk_08); a query block
                                         // with a view bit mask at +0x12 (cull::NearViewBits, I)
    uint64_t query_block = 0;            // a mask select: the view record's query block (VisibleEntry::query_block)
    uint32_t query_slot_count = 0;       // kMaskSel80: the view record's slot count (VisibleEntry::query_slot_count)
    int32_t lod = 0;                     // the LOD (the call's, or the visible entry's)
};

// ---- the drawer index: how the loops use its bits ----------------------------------------------------------------

/// The tail of a drawn instance
enum class InstanceLoopTail {
    kStoredList,     // kStoredList: the stored list's indirect draw of the instance (stored_list_draw_indirect)
    kShapeLod,       // no kPrecompiledList, no select: the shape's LOD mesh (shape_lod_draw), inline
    kPerInstance,    // otherwise: the per-instance draw (instance_lod_list_draw for kPrecompiledList alone, else a hook)
};

/// The index bits of the loop template (DrawerIndex): kStoredList the stored-list tail (the other bits but kGateA,
/// kContextBit8 and kPathBit9 change nothing then); kGateA occl_gating_a before the draw (kStoredList and kShapeLod;
/// a per-instance draw gets the index instead); kContextBit8 the visible list instead of the instance walk;
/// kPrecompiledList and the selects (bits 5..8) the per-instance draw; kPathBit9 the second uniform bind.
template <uint32_t E>
struct InstanceDrawerIndex {
    static constexpr bool kStoredList = (E & DrawerIndex::kStoredList) != 0;
    static constexpr bool kGate = (E & DrawerIndex::kGateA) != 0;
    static constexpr bool kVisibleList = (E & DrawerIndex::kContextBit8) != 0;
    static constexpr bool kList = (E & DrawerIndex::kPrecompiledList) != 0;
    static constexpr bool kSecondBind = (E & DrawerIndex::kPathBit9) != 0;
    static constexpr uint32_t kSelects = E & (DrawerIndex::kPassQueueBit0 | DrawerIndex::kMaskSel20 |
                                              DrawerIndex::kMaskSel40 | DrawerIndex::kMaskSel80);
    static constexpr InstanceLoopTail kTail = kStoredList ? InstanceLoopTail::kStoredList
                                              : (kSelects == 0 && !kList) ? InstanceLoopTail::kShapeLod
                                                                          : InstanceLoopTail::kPerInstance;
};

/// The per-instance draws by (gate, list, selects): index (kGateA) | (kPrecompiledList) << 1 | selects >> 5 << 2.
/// 0 for the two kShapeLod keys (inline). 0x80523890 (key 34) lies outside the region (an identical body folded, I:
/// it has three callers in 0x8368..; entry 264's).
constexpr uint32_t kInstanceDrawKeys = 64;
inline constexpr uint64_t kInstanceDrawFunctions[kInstanceDrawKeys] = {   // the image (the loops' bl targets)
    0,   //  0: gate 0, list 0, selects 0x0
    0,   //  1: gate 1, list 0, selects 0x0
    0x836a8e40,   //  2: gate 0, list 1, selects 0x0
    0x836a9000,   //  3: gate 1, list 1, selects 0x0
    0x836a91b0,   //  4: gate 0, list 0, selects 0x1
    0x836a9360,   //  5: gate 1, list 0, selects 0x1
    0x836a9520,   //  6: gate 0, list 1, selects 0x1
    0x836a97d0,   //  7: gate 1, list 1, selects 0x1
    0x836a9a90,   //  8: gate 0, list 0, selects 0x2
    0x836a9c40,   //  9: gate 1, list 0, selects 0x2
    0x836a9e00,   // 10: gate 0, list 1, selects 0x2
    0x836aa0b0,   // 11: gate 1, list 1, selects 0x2
    0x836aa370,   // 12: gate 0, list 0, selects 0x3
    0x836aa520,   // 13: gate 1, list 0, selects 0x3
    0x836aa6e0,   // 14: gate 0, list 1, selects 0x3
    0x836aa990,   // 15: gate 1, list 1, selects 0x3
    0x836aac50,   // 16: gate 0, list 0, selects 0x4
    0x836aae40,   // 17: gate 1, list 0, selects 0x4
    0x836ab040,   // 18: gate 0, list 1, selects 0x4
    0x836ab450,   // 19: gate 1, list 1, selects 0x4
    0x836ab840,   // 20: gate 0, list 0, selects 0x5
    0x836abc80,   // 21: gate 1, list 0, selects 0x5
    0x836ac0d0,   // 22: gate 0, list 1, selects 0x5
    0x836ac720,   // 23: gate 1, list 1, selects 0x5
    0x836acd80,   // 24: gate 0, list 0, selects 0x6
    0x836ad0e0,   // 25: gate 1, list 0, selects 0x6
    0x836ad450,   // 26: gate 0, list 1, selects 0x6
    0x836ad8d0,   // 27: gate 1, list 1, selects 0x6
    0x836add60,   // 28: gate 0, list 0, selects 0x7
    0x836ae0c0,   // 29: gate 1, list 0, selects 0x7
    0x836ae430,   // 30: gate 0, list 1, selects 0x7
    0x836ae8b0,   // 31: gate 1, list 1, selects 0x7
    0x836aed40,   // 32: gate 0, list 0, selects 0x8
    0x836aef40,   // 33: gate 1, list 0, selects 0x8
    0x80523890,   // 34: gate 0, list 1, selects 0x8
    0x836af150,   // 35: gate 1, list 1, selects 0x8
    0x836af560,   // 36: gate 0, list 0, selects 0x9
    0x836af9b0,   // 37: gate 1, list 0, selects 0x9
    0x836afe10,   // 38: gate 0, list 1, selects 0x9
    0x836b0470,   // 39: gate 1, list 1, selects 0x9
    0x836b0b40,   // 40: gate 0, list 0, selects 0xa
    0x836b0eb0,   // 41: gate 1, list 0, selects 0xa
    0x836b1230,   // 42: gate 0, list 1, selects 0xa
    0x836b16c0,   // 43: gate 1, list 1, selects 0xa
    0x836b1b50,   // 44: gate 0, list 0, selects 0xb
    0x836b1ec0,   // 45: gate 1, list 0, selects 0xb
    0x836b2240,   // 46: gate 0, list 1, selects 0xb
    0x836b26e0,   // 47: gate 1, list 1, selects 0xb
    0x836b2b70,   // 48: gate 0, list 0, selects 0xc
    0x836b2e90,   // 49: gate 1, list 0, selects 0xc
    0x836b31c0,   // 50: gate 0, list 1, selects 0xc
    0x836b3720,   // 51: gate 1, list 1, selects 0xc
    0x836b3c60,   // 52: gate 0, list 0, selects 0xd
    0x836b41f0,   // 53: gate 1, list 0, selects 0xd
    0x836b4790,   // 54: gate 0, list 1, selects 0xd
    0x836b4f30,   // 55: gate 1, list 1, selects 0xd
    0x836b56e0,   // 56: gate 0, list 0, selects 0xe
    0x836b5b70,   // 57: gate 1, list 0, selects 0xe
    0x836b6010,   // 58: gate 0, list 1, selects 0xe
    0x836b65b0,   // 59: gate 1, list 1, selects 0xe
    0x836b6b60,   // 60: gate 0, list 0, selects 0xf
    0x836b6ff0,   // 61: gate 1, list 0, selects 0xf
    0x836b7490,   // 62: gate 0, list 1, selects 0xf
    0x836b7a30,   // 63: gate 1, list 1, selects 0xf
};

constexpr uint32_t instance_draw_key(uint32_t index) {
    return ((index & DrawerIndex::kGateA) ? 1u : 0u) | ((index & DrawerIndex::kPrecompiledList) ? 2u : 0u) |
           (index >> 5 << 2);
}

/// The per-instance draw's arguments by the selects (C, the 446 calls: x3.. in this order)
template <uint32_t E>
struct InstanceDrawArgs {
    static constexpr bool kIndex = (E & DrawerIndex::kGateA) != 0;
    static constexpr bool kConditionalBlock =
        (E & DrawerIndex::kPassQueueBit0) != 0 && (E & DrawerIndex::kMaskSel20) == 0;
    static constexpr bool kQueryBlock =
        (E & (DrawerIndex::kMaskSel20 | DrawerIndex::kMaskSel40 | DrawerIndex::kMaskSel80)) != 0;
    static constexpr bool kSlotCount = (E & DrawerIndex::kMaskSel80) != 0;
};

constexpr uint64_t kInstanceLodListDraw = 0x836a8e40;   // key 2 (kPrecompiledList alone): ported below

// ---- hooks: engine functions the integration defines ---------------------------------------------------------------
// Reused from render/job_record.h: draw_material_bind, model_blocks_per_view ([[M]+0x1e8](M): called here for every
// drawn instance whatever the function, its result unused), occl_gating_a (its fourth argument the instance's index),
// command_call_list. From render/occlusion_gated_draw.h: instance_set_from_handle (X, an InstanceDrawSet here).

/// ubo_object_bind 0x80296c30 (object, job, location, element): the member `element` of the uniform object's current
/// copy bound at the stages and slots of the location word (906 instructions; the same sequence as
/// render::instance_uniform_bind with the job's command buffer, I: not compared). Result (bool) unused.
void ubo_object_bind(uint64_t object, const JobHolder* job, uint32_t location, uint32_t element);

/// The pass view's camera record (see PassViewCamera): a host lookup, the code only adds offsets
const PassViewCamera* pass_view_camera(const RenderPass* pass, uint32_t view_index);

/// f_83607f60 (query, job, view slot, index), 21 instructions: nvnCommandBufferDrawElementsIndirect(cmd,
/// 4 (triangles), w[q+0x28] (index type), a + 0x14, a) with a = R.+8 + [R.+0] +0x80 + R.+0x10 · index, R the 32-byte
/// record [q+0x10] + 32 · (view slot < w[q+8] ? view slot : 0) (the index sign-extended): the instance's draw from a
/// GPU-written argument buffer (I)
void stored_list_draw_indirect(const void* query, const JobHolder* job, uint8_t view_slot, uint32_t index);
/// f_83607f40 (query, job, enable), 8 instructions: nvnCommandBufferSetPrimitiveRestart(cmd, (enable & 1 ?
/// w[q+0x30] : 0) != 0) via f_834bf480
void stored_list_primitive_restart(const void* query, const JobHolder* job, uint32_t enable);

/// A per-instance draw other than instance_lod_list_draw: function(SI, job, ctx, the passed arguments of call in
/// order, lod). The 61 functions 0x836a9000..0x836b7a30 and 0x80523890 (kInstanceDrawFunctions), 105..492
/// instructions, not ported. Read (I, 0x836a9000, 0x836a91b0, 0x836aac50 only): [[SI+8]]+0x1e8 called, nothing at a
/// LOD at or past the shape's LOD count; kGateA: occl_gating_a(query, job, view slot, index) first; the
/// conditional block: the context's conditional render state (+0xc0 / +0xc8) re-set to the block's report when it
/// changes and the block's view bit (h[+0x12] >> view slot) is set, as the gated visible loop; kMaskSel40: the draw
/// between ResetCounter and ReportCounter into the query block's slot (per view · view + shape index, as the queried
/// visible loop); the draw itself the LOD's precompiled list (kPrecompiledList) or the shape's LOD mesh
/// (shape_lod_draw); the triangles counted.
void instance_draw_call(uint64_t function, const ShapeItem* item, const JobHolder* job, InstanceDrawContext* ctx,
                        const InstanceDrawCall& call);

/// The table entries whose functions lie outside this region (DrawerIndex::kListLoop, kListLoopQueried,
/// kListLoopGated: inlined by draw_occlusion_gated_b, never called through the table, I)
int32_t instance_drawer_elsewhere(uint32_t index, const InstanceDrawSet* set, InstanceDrawContext* ctx,
                                  const ShapeItem* item, int32_t lod, uint32_t mask);

// ---- the region's functions ----------------------------------------------------------------------------------------

/// stored_list_begin 0x836a8da0 (SI, ctx, &location, &second location, second): the geometry mode and the material of
/// the first instance, the locations, the primitive restart on; bit 0 of draw_material_bind's result
uint32_t stored_list_begin(const ShapeItem& item, InstanceDrawContext& ctx, uint32_t* location,
                           uint32_t* second_location, uint32_t second);

/// instance_lod_list_draw 0x836a8e40 (SI, job, ctx, lod): the LOD's precompiled list called, its triangles counted
void instance_lod_list_draw(const ShapeItem& item, const JobHolder* job, InstanceDrawContext& ctx, int32_t lod);

/// The instance loop of drawer index E (0x8366d820..: one function per index)
template <uint32_t E>
int32_t draw_instance_loop(const InstanceDrawSet& set, InstanceDrawContext& ctx, const ShapeItem& item, int32_t lod,
                           uint32_t mask);

extern template int32_t draw_instance_loop<8>(const InstanceDrawSet&, InstanceDrawContext&, const ShapeItem&, int32_t,
                                              uint32_t);
extern template int32_t draw_instance_loop<268>(const InstanceDrawSet&, InstanceDrawContext&, const ShapeItem&,
                                                int32_t, uint32_t);

/// The engine's call of table entry index (draw_occlusion_gated_b's instance_set_drawer_call for an index): the loop,
/// draw_bind_object_ubo, draw_precompiled_c, or instance_drawer_elsewhere
int32_t instance_drawer_call(uint32_t index, const InstanceDrawSet& set, InstanceDrawContext& ctx,
                             const ShapeItem& item, int32_t lod, uint32_t mask);

}  // namespace hr::port::render
