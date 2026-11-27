// Verified against 0x8366d820..0x836a8c6c (entries 0, 1, 2, 3, 4, 6, 7, 16, 17, 24 by line; the per-instance
//   draw's arguments in 10, 34, 36, 64, 128, 160, 256, 288, 292), 0x836a8da0..0x836a8e3c, 0x836a8e40..0x836a8ffc by line
//   on 2026-11-27: 0 deviations fixed. The 507 entries by an independent capstone normalization (branch targets
//   relative, calls abstracted, registers renamed): 62 bodies, one per key (8 stored-list by bits 1, 2, 4; 8 shape LOD,
//   6 LOD list, 5 x 8 per-instance argument sets by bits 1, 2, 4), entry 511 differing only by one trailing udf; every
//   entry's non-common bl target is kInstanceDrawFunctions[instance_draw_key(e)], none for keys 0 and 1; binds 2 with
//   bit 4; occl_gating_a only on stored-list and shape LOD entries with bit 1 (work/re-scratch/p2/verify_inst/).
//
// The instance loops of the drawer table 0x84c304a0 (0x8366d820..0x836a8c6c), stored_list_begin 0x836a8da0 and
// instance_lod_list_draw 0x836a8e40; the overview and the table map are in render/instance_drawers.h. The template's
// parts are `if constexpr` on the index bits; the addresses in the section comments are those of entry 0 (0x8366d820:
// the instance walk, kShapeLod), entry 4 (0x8366e0e0: the visible list), entry 1 (0x8366da50: the stored list),
// entry 2 (0x8366dc60: kGateA), entry 16 (0x8366f1f0: kPathBit9) and entry 288 (0x8368eb80: a per-instance draw with
// every argument but the index), where a part is theirs. Exactness: the sphere test's fmul / fmla / fadd / fsub in the
// engine's order (each fmla a std::fma), fmaxv as a64.h's fmaxv4, the compares' NaN sides noted; the call's LOD signed
// (b.ge, smaddl), a visible entry's unsigned (b.hs, umaddl; a byte: the same); every call in the code's order, the
// instance's fields read after the uniform bind where the code reads them there.
#include "port/render/instance_drawers.h"

#include <array>
#include <cmath>
#include <utility>

#include "port/a64.h"
#include "port/render/draw_bind_object_ubo.h"
#include "port/render/draw_precompiled_c.h"
#include "port/render/geometry_mode_set.h"
#include "port/render/shape_lod_draw.h"

namespace hr::port::render {

namespace {

using cull::Instance;
namespace InstanceFlag = cull::InstanceFlag;
using cull::InstanceViewRecord;
using cull::VisibleEntry;
using cull::VisibleList;

int32_t add_triangles(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }

/// The instance's member of its uniform object: ((unk_88 >> 2) & 3) · unk_84 + (unk_88 & 3) (ubfx; and; madd w), the
/// same slot as VisibleEntry::slot (cull_visible_list_add)
uint32_t instance_element(const Instance& inst) {
    const uint32_t bits = inst.unk_88;
    return ((bits >> 2) & 3u) * (uint32_t)inst.unk_84 + (bits & 3u);
}

/// The sphere test of the instance walk (entry 0: 0x8366d970..0x8366d9dc): the centre into view space by the camera's
/// columns (ld1 v1..v4; fmul, fmla, fmla, fadd), then the near and far distances and the four side planes (ld4; fmul,
/// fmla, fmla, fsub; fmaxv). True: drawn.
bool instance_sphere_in_camera(const PassViewCamera& c, const float* sphere) {
    const float x = sphere[0], y = sphere[1];                             // ldp s0, s5, [x8]
    const float z = sphere[2], r = sphere[3];                             // ldp s5, s0, [x8, #8]
    float view[3];
    for (int i = 0; i < 3; i++)
        view[i] = c.view_columns[3][i] +
                  std::fma(c.view_columns[2][i], z, std::fma(c.view_columns[1][i], y, c.view_columns[0][i] * x));
    const float depth = -view[2];                                         // fneg
    if (c.near_distance - r > depth) return false;                       // fcmp; b.gt: not taken on NaN
    if (c.far_distance < depth - r) return false;                        // fcmp; b.mi: not taken on NaN
    float m[4];
    for (int j = 0; j < 4; j++)
        m[j] = std::fma(c.side_planes[j][2], view[2],
                        std::fma(c.side_planes[j][1], view[1], c.side_planes[j][0] * view[0])) -
               c.side_planes[j][3];
    return fmaxv4(m) < r;                                                 // b.pl skips: culled on NaN
}

/// The first drawn instance (entry 0: 0x8366d9e4..0x8366da14; entry 1: 0x8366dc24..0x8366dc48): the geometry mode and
/// the material (stored_list_begin for kStoredList), the location word(s); false: the loop returns -1
template <uint32_t E>
bool instance_loop_begin(InstanceDrawContext& ctx, const ShapeItem& item, uint32_t& location,
                         uint32_t& second_location) {
    using Index = InstanceDrawerIndex<E>;
    if constexpr (Index::kStoredList) {
        uint32_t first = location;                                        // [x29-4]: -1 at the entry
        if (!(stored_list_begin(item, ctx, &first, &second_location, Index::kSecondBind ? 1u : 0u) & 1)) return false;
        location = first;
    } else {
        context_geometry_mode_set(ctx, *item.shape);
        if (!(draw_material_bind(&ctx, &item, 0) & 1)) return false;      // tbz w0, #0
        const auto& locations = static_cast<const InstanceProgramLocations&>(*ctx.bound_program->locations);
        location = locations.instance_location;                           // [[[ctx+0xd8]]+0x20]
        if constexpr (Index::kSecondBind) second_location = locations.second_location;   // ldp w, w [+0x20]
    }
    return true;
}

/// A drawn instance's draw (entry 0: 0x8366d918..0x8366d964; entry 1: 0x8366db48..0x8366db5c; entry 2:
/// 0x8366dd58..; entry 288: 0x8368ecb0..0x8368ecf0). index: the instance's (or the visible entry's) index; call:
/// the per-instance draw's arguments, read by the caller after the uniform bind.
template <uint32_t E>
void instance_loop_draw(InstanceDrawContext& ctx, const ShapeItem& item, const JobHolder* job, uint32_t index,
                        const InstanceDrawCall& call) {
    using Index = InstanceDrawerIndex<E>;
    if constexpr (Index::kTail == InstanceLoopTail::kStoredList) {
        const uint8_t view_slot = ctx.view_slot;                          // ldrb [x22+0x38] (once)
        if constexpr (Index::kGate) occl_gating_a(item.occlusion_query, job, view_slot, index);   // result unused
        stored_list_draw_indirect(item.occlusion_query, job, view_slot, index);
    } else if constexpr (Index::kTail == InstanceLoopTail::kShapeLod) {
        if constexpr (Index::kGate) occl_gating_a(item.occlusion_query, job, ctx.view_slot, index);   // result unused
        const auto& shape = static_cast<const InstancedShapeResource&>(*item.shape);   // ldr [SI+0x68] before the call
        model_blocks_per_view(item.model);                                // blr [[M]+0x1e8], always; result unused
        if (call.lod < (int32_t)shape.lod_count) {                        // cmp w, w; b.ge (the entry's: b.hs)
            shape_lod_draw(shape, job, call.lod, 1);
            ctx.triangle_count = add_triangles(ctx.triangle_count,
                                               shape.lod_draw_lists[(int64_t)call.lod].triangle_count);
        }
    } else {
        constexpr uint64_t function = kInstanceDrawFunctions[instance_draw_key(E)];
        if constexpr (function == kInstanceLodListDraw) instance_lod_list_draw(item, job, ctx, call.lod);
        else instance_draw_call(function, &item, job, &ctx, call);
    }
}

}  // namespace

// ==== stored_list_begin 0x836a8da0..0x836a8e3c ========================================================================

/// The first instance of a stored-list loop: the geometry mode, the material; on success the location word(s) (the
/// program re-read for the second) and the stored list's primitive restart turned on
uint32_t stored_list_begin(const ShapeItem& item, InstanceDrawContext& ctx, uint32_t* location,
                           uint32_t* second_location, uint32_t second) {
    context_geometry_mode_set(ctx, *item.shape);                          // 0x836a8dd4
    const uint32_t result = draw_material_bind(&ctx, &item, 0);           // 0x836a8de4
    if (result & 1) {
        *location = ctx.bound_program->locations->instance_location;     // 0x836a8df0..0x836a8dfc
        if (second & 1)                                                   // tbz w22, #0
            *second_location =
                static_cast<const InstanceProgramLocations&>(*ctx.bound_program->locations).second_location;
        stored_list_primitive_restart(item.occlusion_query, ctx.job, 1);  // 0x836a8e14..0x836a8e20
    }
    return result & 1;
}

// ==== instance_lod_list_draw 0x836a8e40..0x836a8efc ===================================================================

/// The model's block count function called (always; its result unused), then for a LOD below the shape's LOD count
/// its precompiled list: cmd+0x10 = 1, the list's inline copy when w[[g_84ca2dd8]] != 0 and it fits (0x836a8efc..
/// 0x836a8fd8, the copy render_job_record inlines at 0x80088590.., I), else nvnCommandBufferCallCommands(cmd, 1,
/// &list+0x50): the command_call_list hook. The triangles counted (the list re-read).
void instance_lod_list_draw(const ShapeItem& item, const JobHolder* job, InstanceDrawContext& ctx, int32_t lod) {
    const auto& shape = static_cast<const InstancedShapeResource&>(*item.shape);   // 0x836a8e5c (before the call)
    model_blocks_per_view(item.model);                                    // 0x836a8e78 blr
    if (lod >= (int32_t)shape.lod_count) return;                          // cmp w20, w8; b.ge
    command_call_list(job->command_buffer, &shape.lod_draw_lists[(int64_t)lod].command_list);   // smaddl 0x270
    ctx.triangle_count = add_triangles(ctx.triangle_count, shape.lod_draw_lists[(int64_t)lod].triangle_count);
}

// ==== the instance loops 0x8366d820..0x836a8c6c ========================================================================

/// One loop of the table (see render/instance_drawers.h): the instance walk or the visible list, the first drawn
/// instance's material, per drawn instance the uniform bind(s) and the tail; a stored-list loop turns the primitive
/// restart off after a drawn instance. Returns the drawn count, -1 when the material is refused.
template <uint32_t E>
int32_t draw_instance_loop(const InstanceDrawSet& set, InstanceDrawContext& ctx, const ShapeItem& item, int32_t lod,
                           uint32_t mask) {
    using Index = InstanceDrawerIndex<E>;
    using Args = InstanceDrawArgs<E>;
    const JobHolder* job = ctx.job;                                       // ldr [x1+0x28]
    uint32_t location = LocationWord::kNone;                              // mov w, #-1
    uint32_t second_location = LocationWord::kNone;
    int32_t drawn = 0;
    if constexpr (!Index::kVisibleList) {
        // ---- entry 0: 0x8366d844..0x8366d890: the instance walk's setup ----
        const uint32_t count = set.draw_count;                            // ldrh [x0+0x22]
        if (count == 0) return 0;                                         // cbz
        const uint32_t instance_mask = mask & 0xffff;                     // and w24, w4, #0xffff
        const PassViewCamera& camera = *pass_view_camera(ctx.pass, ctx.view_index);   // umaddl 0x480; +0x60
        for (uint64_t k = 0; k < count; ++k) {
            // ---- 0x8366d894..0x8366d8ec: the instance's tests (prfm ignored) ----
            const Instance& inst = *set.instances[k];
            if (!(inst.flags & InstanceFlag::kDraw)) continue;            // tbnz w8, #0
            if (!((inst.view_mask >> (ctx.view_slot & 31)) & 1)) continue;   // lsr w (mod 32); tbz #0
            if ((inst.unk_80 & instance_mask) != 0) continue;             // tst; b.ne
            if ((set.params->flags >> InstanceSetFlag::kSphereTestBit & 1) &&
                !instance_sphere_in_camera(camera, inst.world_sphere))    // tbnz w8, #3 -> 0x8366d970
                continue;
            // ---- 0x8366d8f0..0x8366d914 (0x8366f2c8..0x8366f310 with kPathBit9): the first, the bind(s) ----
            if (drawn == 0 && !instance_loop_begin<E>(ctx, item, location, second_location)) return -1;
            ubo_object_bind(inst.unk_10, job, location, instance_element(inst));
            if constexpr (Index::kSecondBind)
                ubo_object_bind(inst.unk_10, job, second_location, instance_element(inst));   // fields re-read
            // ---- entry 288: 0x8368ecb0..0x8368ecec: the per-instance draw's arguments (after the bind) ----
            InstanceDrawCall call;
            if constexpr (Args::kIndex) call.index = (uint32_t)k;
            if constexpr (Index::kTail == InstanceLoopTail::kPerInstance) {
                if constexpr (Args::kConditionalBlock)
                    call.conditional_block = (inst.flags & InstanceFlag::kEntryFrom90) ? inst.unk_90 : 0;   // tst; csel eq
                if constexpr (Args::kQueryBlock) {
                    const InstanceViewRecord& record = inst.view_records[ctx.view_slot];   // lsl #6
                    call.query_block = record.query_block;                // [rec+0x18]
                    if constexpr (Args::kSlotCount) call.query_slot_count = record.query_slot_count;   // [rec+0x28]
                }
            }
            call.lod = lod;
            instance_loop_draw<E>(ctx, item, job, (uint32_t)k, call);
            drawn = drawn + 1;
        }
    } else {
        // ---- entry 4: 0x8366e104..0x8366e160: the visible list's setup ----
        const uint32_t view = ctx.view_slot;
        const VisibleList& list = set.visible_lists[set.view_count > view ? view : 0u];   // cmp; csel hi
        const VisibleEntry* entries = list.entries;
        if (entries == nullptr) return 0;                                 // cbz
        const int32_t count = list.count;
        if (count < 1) return 0;                                          // cmp #1; b.lt
        const uint32_t instance_mask = mask & 0xffff;
        const uint32_t view_bit = 1u << (ctx.view_index & 31);            // lsl w (mod 32)
        for (uint64_t k = 0; k < (uint64_t)(uint32_t)count; ++k) {
            // ---- 0x8366e164..0x8366e184: the entry's tests ----
            const VisibleEntry& e = entries[k];
            if ((e.visibility_mask & view_bit) == 0 || (e.unk_20 & instance_mask) != 0) continue;   // ccmp; b.ne
            // ---- 0x8366e188..0x8366e1a4: the first, the bind(s) ----
            if (drawn == 0 && !instance_loop_begin<E>(ctx, item, location, second_location)) return -1;
            ubo_object_bind(e.unk_00, job, location, e.slot);
            if constexpr (Index::kSecondBind) ubo_object_bind(e.unk_00, job, second_location, e.slot);
            // ---- the per-instance draw's arguments (entry 292: 0x8368f520..: ldp +0x08, +0x10; +0x18; the LOD) ----
            InstanceDrawCall call;
            if constexpr (Args::kIndex) call.index = (uint32_t)k;
            if constexpr (Index::kTail == InstanceLoopTail::kPerInstance) {
                if constexpr (Args::kConditionalBlock) call.conditional_block = e.unk_08;
                if constexpr (Args::kQueryBlock) call.query_block = e.query_block;
                if constexpr (Args::kSlotCount) call.query_slot_count = e.query_slot_count;
            }
            call.lod = e.lod;                                             // ldurb [e+0x26]
            instance_loop_draw<E>(ctx, item, job, (uint32_t)k, call);
            drawn = drawn + 1;
        }
    }
    // ---- entry 1: 0x8366dbdc..0x8366dbf4: the stored list's primitive restart off ----
    if constexpr (Index::kStoredList) {
        if (drawn >= 1) stored_list_primitive_restart(item.occlusion_query, job, 0);   // cmp #1; b.lt
    }
    return drawn;
}

template int32_t draw_instance_loop<8>(const InstanceDrawSet&, InstanceDrawContext&, const ShapeItem&, int32_t,
                                       uint32_t);
template int32_t draw_instance_loop<268>(const InstanceDrawSet&, InstanceDrawContext&, const ShapeItem&, int32_t,
                                         uint32_t);

// ==== the table's calls ===============================================================================================

namespace {

using Loop = int32_t (*)(const InstanceDrawSet&, InstanceDrawContext&, const ShapeItem&, int32_t, uint32_t);

template <uint32_t... I>
constexpr auto make_loops(std::integer_sequence<uint32_t, I...>) {
    return std::array<Loop, sizeof...(I)>{&draw_instance_loop<I>...};
}

constexpr auto kLoops = make_loops(std::make_integer_sequence<uint32_t, kDrawerTableEntries>{});   // 0x84c304a0

}  // namespace

int32_t instance_drawer_call(uint32_t index, const InstanceDrawSet& set, InstanceDrawContext& ctx,
                             const ShapeItem& item, int32_t lod, uint32_t mask) {
    index &= kDrawerTableEntries - 1;
    if (index == 0x008) return draw_bind_object_ubo(set, ctx, item, lod, mask);
    if (index == 0x10c) return draw_precompiled_c(set, ctx, item, lod, mask);
    if (index == DrawerIndex::kListLoop || index == DrawerIndex::kListLoopQueried ||
        index == DrawerIndex::kListLoopGated)
        return instance_drawer_elsewhere(index, &set, &ctx, &item, lod, mask);
    return kLoops[index](set, ctx, item, lod, mask);
}

}  // namespace hr::port::render
