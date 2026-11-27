// Verified against 0x800955a0 .. 0x80099440 by line on 2026-11-27: 0 deviations fixed
//
// draw_occlusion_gated_b 0x800955a0: the drawer dispatch and the three drawers it inlines, in the order of their code
// (the overview is in render/occlusion_gated_draw.h). The function has no float operation. Exactness: the integer
// widths and signedness are the code's (the unsigned 32-bit products of umaddl / madd, the sign-extended slots and
// report indices, the unsigned compares); every store and every call is in the code's order; the loads after a call
// are re-read where the code re-reads them.
#include "port/render/occlusion_gated_draw.h"

namespace hr::port::render {

namespace {

using cull::InstanceSet;
using cull::VisibleEntry;
using cull::VisibleList;

uint32_t add_w(uint32_t a, uint32_t b) { return a + b; }
int32_t add_triangles(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }

/// The view's visible list: a view slot at or past the set's view count takes list 0 (cmp; b.ls / csel hi)
const VisibleList& view_visible_list(const InstanceSet& set, const DrawContext& ctx) {
    const uint32_t view = ctx.view_slot;
    return set.visible_lists[set.view_count > view ? view : 0u];
}

/// The first visible instance of a loop: the geometry mode when it changed (the record loop's own sequence,
/// 0x80087578 / 0x800882cc), then the material; false when draw_material_bind refuses (the loop returns). location
/// is the bound program's instance location word ([[ctx+0xd8]]+0x20).
bool first_instance_setup(InstanceDrawContext& ctx, const ShapeItem& item, uint32_t& location) {
    const uint8_t mode = item.shape->geometry_mode;                       // 0x80095f0c [[SI+0x68]+0x69e]
    if (mode != ctx.geometry_mode) {                                      // 0x80095f18
        ctx.geometry_mode = mode;                                         // 0x80096680 (before the call)
        command_set_geometry_mode(ctx.job->command_buffer, mode);         // 0x800966a0
        if (mode == GeometryMode::kMode1 || (ctx.flags & ContextFlag::kGeometryMode1))   // 0x800966a8 ccmp
            ctx.flags = (ctx.flags & ~ContextFlag::kGeometryMode1) |
                        (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);   // 0x800966d4
    }
    if (!(draw_material_bind(&ctx, &item, 0) & 1)) return false;          // 0x80095f24 tbz
    location = ctx.bound_program->locations->instance_location;           // 0x80095f2c..0x80095f38
    return true;
}

/// One stage's bind of the object's range: the uniform block's bind and the storage block's bind are inlined as the
/// NVN calls, any other bind is called. The bind slot is re-read for each stage (e.g. 0x800960ac).
void bind_stage(const UniformObject& obj, uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address,
                uint64_t size) {
    const uint64_t function = obj.vtable->bind;
    if (function == kUniformBlockBind) command_bind_uniform_buffer(cmd, stage, slot, address, size);
    else if (function == kStorageBlockBind) command_bind_storage_buffer(cmd, stage, slot, address, size);
    else uniform_object_bind(function, &obj, cmd, stage, slot, address, size);
}

/// The model's per-view block count of the record loop (0x80095cc4..0x80095ce8, the default model_shape_item_count
/// inlined as h[model+0xf4])
uint32_t blocks_per_view(const DrawModel& model) {
    if (model.blocks_per_view_function == kModelShapeItemCount) return model.blocks_per_view;
    return model_blocks_per_view(&model);
}

/// The report of the instance's query into its slot `index` (+ the block's base slots_per_row · row): the slot's flag
/// byte marked (an index at or past flag_count marks byte 0; the index is sign-extended), then
/// nvnCommandBufferReportCounter at the slot's 32-byte report. The same sequence as render_job_record's model block
/// bind (0x80087640..0x800876dc); the fields are re-read after the address call.
void query_report(const InstanceDrawContext& ctx, QueryReportBlock& block, uint32_t index) {
    uint32_t flag = (uint32_t)block.slots_per_row * block.row + index;    // madd
    uint8_t* flags = block.slot_flags;
    flag = flag < block.flag_count ? flag : 0u;                           // cmp; b.hs -> 0
    flags[(int64_t)(int32_t)flag] |= QueryReportBlock::kSlotIssued;       // ldrb / strb [x, w, sxtw]
    const uint64_t cmd = ctx.job->command_buffer;
    const uint64_t base = block_buffer_gpu_address(&block.buffer);
    const uint32_t slot = (uint32_t)block.slots_per_row * block.row + index;
    command_report_counter(cmd, base + ((uint64_t)slot << kReportShift));   // nvnCommandBufferReportCounter
}

}  // namespace

// ==== the instance's uniform bind (inlined in each loop) =============================================================

/// The member `element` of the object's current copy, at base + aligned size · (elements · copy + element), bound at
/// the stages the location word names. The aligned size is (size + a − 1) & −b with a and b two calls of the
/// alignment slot (inlined for the uniform and the storage block; after an unknown first call the slot is re-read).
/// The alignment runs before the word is tested; no bind at all for LocationWord::kNone. The mode byte picks the
/// stages (LocationMode); the test of b2 for the fragment stage also runs, never true, in the modes other than
/// kGraphics, kMesh and kAllStages (0x80097a88, 0x80097b40). The three copies: 0x80095738..0x80095860 (queried
/// loop), 0x80095b34..0x80095cac (gated loop), 0x80095ff0..0x80096124 (plain loop), each with its out-of-line blocks
/// 0x800962bc.. / 0x80096d20..
void instance_uniform_bind(const InstanceDrawContext& ctx, const UniformObject& obj, uint32_t element,
                           uint32_t location) {
    uniform_object_bind_location(obj, ctx.job->command_buffer, element, location);
}

void uniform_object_bind_location(const UniformObject& obj, uint64_t cmd, uint32_t element, uint32_t location) {
    // 0x80095ff4..0x80096020, 0x80096d20..0x80096d60, 0x80098b04..: the aligned size
    const uint32_t copies = obj.copies;
    const uint64_t base = obj.base_address;
    const uint32_t elements = obj.element_count;
    const uint32_t size = obj.size;
    uint64_t function = obj.vtable->alignment;
    uint32_t padded;
    uint32_t alignment;
    if (function == kUboAlignmentGet) {
        padded = add_w(size, kUboAlignment - 1);                          // add w, #0xff
        alignment = kUboAlignment;
    } else {
        uint32_t first;
        if (function == kSsbAlignmentGet) {
            first = obj.storage_alignment;                                // (function stays: g_84cb4fa8 holds it)
        } else {
            first = uniform_object_alignment(function, &obj);
            function = obj.vtable->alignment;                             // re-read after the call
        }
        padded = add_w(size, first) - 1u;
        if (function == kUboAlignmentGet) alignment = kUboAlignment;
        else if (function == kSsbAlignmentGet) alignment = obj.storage_alignment;
        else alignment = uniform_object_alignment(function, &obj);
    }
    // 0x8009602c..0x80096054: no location at all
    if (location == LocationWord::kNone) return;                          // cmn w, #1 (the four bytes re-joined)
    // 0x80096058..0x80096098: the address, the size (re-read), the slots
    const uint64_t index = (uint64_t)elements * (uint64_t)(copies >> UniformObject::kCurrentCopyShift) + element;
    const uint32_t member = padded & (0u - alignment);                    // neg; and
    const uint64_t address = (uint64_t)(uint32_t)index * (uint64_t)member + base;   // umaddl (the low 32 bits)
    const uint64_t bound_size = obj.size;
    const uint32_t mode = location >> LocationWord::kModeShift;
    const uint32_t b0 = location & 0xff;
    const int32_t slot0 = (int8_t)(uint8_t)location;                      // sxtb
    const int32_t slot1 = (int8_t)(uint8_t)(location >> LocationWord::kSlot1Shift);
    const int32_t slot2 = (int8_t)(uint8_t)(location >> LocationWord::kSlot2Shift);   // sbfx #16, #8
    const bool b1_set = ((location >> LocationWord::kSlot1Shift) & 0xff) != LocationWord::kNoSlot;   // bics
    const bool fragment = (location >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((location >> LocationWord::kSlot2Shift) & 0xff) <= 0xfe;   // b.lo; b.ls / b.hi
    switch ((LocationMode)mode) {
    case LocationMode::kGraphics:                                         // 0x8009609c..0x80096124
        if (b0 != LocationWord::kNoSlot) bind_stage(obj, cmd, ShaderStage::kVertex, slot0, address, bound_size);
        if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);
        if (b1_set) bind_stage(obj, cmd, ShaderStage::kGeometry, slot1, address, bound_size);
        return;
    case LocationMode::kMesh:                                             // 0x80096538..0x800965b8
        if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);
        if (b0 != LocationWord::kNoSlot) bind_stage(obj, cmd, ShaderStage::kTask, slot0, address, bound_size);
        if (b1_set) bind_stage(obj, cmd, ShaderStage::kMesh, slot1, address, bound_size);
        return;
    case LocationMode::kAllStages:                                        // 0x80097c04..
        if (b0 == LocationWord::kNoSlot) return;
        bind_stage(obj, cmd, ShaderStage::kVertex, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kFragment, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kGeometry, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kCompute, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kTask, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kMesh, slot0, address, bound_size);
        return;
    default:
        break;
    }
    // the other modes: the fragment test (never true here), then kCompute / kStage8
    if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);
    if ((LocationMode)mode == LocationMode::kCompute) {
        if (b0 != LocationWord::kNoSlot) bind_stage(obj, cmd, ShaderStage::kCompute, slot0, address, bound_size);
    } else if ((LocationMode)mode == LocationMode::kStage8 && b0 != LocationWord::kNoSlot) {
        bind_stage(obj, cmd, ShaderStage::kStage8, slot0, address, bound_size);
    }
}

// ==== the queried loop (0x807cfa00 inlined): 0x800956a0..0x800959ec ==================================================

/// Each visible instance's LOD list, its draw counted into its query block: the counter reset, the list called, the
/// count reported at the slot per_view · view + shape index. An instance without a block only calls the list. The
/// model's block count is taken for every visible instance, before the LOD test.
void draw_visible_list_queried(const InstanceSet& set, InstanceDrawContext& ctx, const ShapeItem& item,
                               uint32_t mask) {
    // 0x800956a0..0x80095700: the list, the view bit, the mask
    const VisibleList& list = view_visible_list(set, ctx);
    const VisibleEntry* entries = list.entries;
    if (entries == nullptr) return;                                       // cbz -> 0x80096270
    const int32_t count = list.count;
    if (count < 1) return;                                                // b.lt
    const uint32_t instance_mask = mask & 0xffff;
    const uint32_t view_bit = 1u << (ctx.view_index & 31);                // lsl w (mod 32)
    uint32_t location = LocationWord::kNone;
    int32_t drawn = 0;
    for (int64_t k = 0; k < (int64_t)(uint32_t)count; ++k) {
        // 0x80095714..0x80095730: the view and the mask (prfm ignored)
        const VisibleEntry& e = entries[k];
        if ((e.visibility_mask & view_bit) == 0 || (e.unk_20 & instance_mask) != 0) continue;   // ccmp; b.ne
        // 0x80095734, 0x80095a00..0x80095a34: the first visible instance
        if (drawn == 0 && !first_instance_setup(ctx, item, location)) return;
        instance_uniform_bind(ctx, *uniform_object_from_handle(e.unk_00), e.slot, location);
        // 0x80095860..0x800958a4: the instance's block and LOD, the model's block count
        QueryReportBlock* block = query_report_block_from_handle(e.query_block);
        const uint32_t lod = e.lod;
        const uint32_t view = ctx.view_slot;
        const DrawModel& model = *item.model;
        const auto& shape = static_cast<const InstancedShapeResource&>(*item.shape);
        const uint32_t shape_index = item.shape_index;
        const uint32_t per_view = blocks_per_view(model);
        if (lod < shape.lod_count) {                                      // b.hs -> 0x800959cc
            // 0x800958a8..0x800959a8, 0x800969c4..0x80096af8: the list and the query
            const LodDrawList& lod_list = shape.lod_draw_lists[lod];      // umaddl 0x270
            const uint64_t cmd = ctx.job->command_buffer;
            if (block == nullptr) {
                command_call_list(cmd, &lod_list.command_list);           // 0x800969c4.. -> 0x8009599c
            } else {
                command_reset_counter(cmd);                                 // nvnCommandBufferResetCounter(cmd, 1)
                command_call_list(ctx.job->command_buffer, &lod_list.command_list);
                query_report(ctx, *block, per_view * view + shape_index);   // 0x8009592c madd
            }
            // 0x800959ac..0x800959c8: the triangles (the list re-read)
            ctx.triangle_count = add_triangles(ctx.triangle_count, shape.lod_draw_lists[lod].triangle_count);
        }
        drawn = drawn + 1;                                                // 0x800959d8
    }
}

// ==== the gated loop (0x808ef6b0 inlined): 0x80095a90..0x80095f04 ====================================================

/// Each visible instance's LOD list under conditional render on its query block's report at index = per_view · view
/// + shape index, and its draw counted into the report at index + the entry's slot count. The conditional state is
/// kept in the context: set again only when the block or the index changes (render enabled first when a block was
/// set); an instance without a block re-enables rendering (when a block was set) and clears the state.
void draw_visible_list_gated(const InstanceSet& set, InstanceDrawContext& ctx, const ShapeItem& item,
                             uint32_t mask) {
    // 0x80095a90..0x80095af0: the list, the view bit, the mask
    const VisibleList& list = view_visible_list(set, ctx);
    const VisibleEntry* entries = list.entries;
    if (entries == nullptr) return;
    const int32_t count = list.count;
    if (count < 1) return;
    const uint32_t instance_mask = mask & 0xffff;
    const uint32_t view_bit = 1u << (ctx.view_index & 31);
    uint32_t location = LocationWord::kNone;
    int32_t drawn = 0;
    for (int64_t k = 0; k < (int64_t)(uint32_t)count; ++k) {
        // 0x80095b10..0x80095b2c
        const VisibleEntry& e = entries[k];
        if ((e.visibility_mask & view_bit) == 0 || (e.unk_20 & instance_mask) != 0) continue;
        // 0x80095b30, 0x80095f08..0x80095f3c
        if (drawn == 0 && !first_instance_setup(ctx, item, location)) return;
        instance_uniform_bind(ctx, *uniform_object_from_handle(e.unk_00), e.slot, location);
        // 0x80095cac..0x80095cf4: the instance's block, slot count and LOD, the model's block count
        QueryReportBlock* block = query_report_block_from_handle(e.query_block);
        const uint32_t slot_count = e.query_slot_count;
        const uint32_t lod = e.lod;
        const DrawModel& model = *item.model;
        const auto& shape = static_cast<const InstancedShapeResource&>(*item.shape);
        const uint32_t shape_index = item.shape_index;
        const uint32_t view = ctx.view_slot;
        const uint32_t per_view = blocks_per_view(model);
        if (lod < shape.lod_count) {                                      // b.hs -> 0x80095ee8
            const uint32_t index = per_view * view + shape_index;         // 0x80095cf8 madd
            const LodDrawList* lists = shape.lod_draw_lists;              // 0x80095cfc
            if (block != nullptr) {
                // 0x80095d04..0x80095dfc, 0x800967fc.., 0x80096820.., 0x80096ce4..: the reset, the conditional
                command_reset_counter(ctx.job->command_buffer);             // nvnCommandBufferResetCounter(cmd, 1)
                block->unk_28 = ctx.unk_4c;                               // 0x80095d3c
                const bool same = index == (uint32_t)ctx.conditional_index && block == ctx.conditional_block;
                if (!same) {
                    if (ctx.conditional_block != nullptr)                 // 0x80095d60 (the value read at 0x80095d44)
                        command_set_render_enable(ctx.job->command_buffer, kRenderEnable);
                    const uint64_t cmd = ctx.job->command_buffer;
                    const uint64_t base = block_buffer_gpu_address(&block->buffer);
                    const uint32_t slot = (uint32_t)block->slots_per_row * block->row + index;
                    command_set_render_enable_conditional(cmd, kConditionalRenderMode,
                                                          base + ((uint64_t)slot << kReportShift));
                    ctx.conditional_block = block;                        // 0x80095df8
                    ctx.conditional_index = (int32_t)index;               // 0x80095dfc
                }
            } else {
                // 0x80096790..0x800967f8: no block: render enabled, the state cleared
                const QueryReportBlock* current = ctx.conditional_block;
                if (current != nullptr || index != (uint32_t)ctx.conditional_index) {   // cbnz; b.eq
                    if (current != nullptr) command_set_render_enable(ctx.job->command_buffer, kRenderEnable);
                    ctx.conditional_block = nullptr;
                    ctx.conditional_index = InstanceDrawContext::kNoConditionalIndex;
                }
            }
            // 0x80095e00..0x80095e3c, 0x8009684c..: the list
            command_call_list(ctx.job->command_buffer, &lists[lod].command_list);
            // 0x80095e40..0x80095ec8, 0x800966dc, 0x800968b0..: the query's report at index + the slot count
            if (block != nullptr) query_report(ctx, *block, index + slot_count);   // 0x80095e4c add
            // 0x80095ecc..0x80095ee4: the triangles (the list re-read)
            ctx.triangle_count = add_triangles(ctx.triangle_count, shape.lod_draw_lists[lod].triangle_count);
        }
        drawn = drawn + 1;                                                // 0x80095ef0
    }
}

// ==== the plain loop (draw_visible_list_loop 0x80861440 inlined): 0x80095f50..0x800961d4 =============================

/// Each visible instance's LOD list, called. The model's block count function is still called when it is not the
/// default; its result is not used (0x80096d64).
void draw_visible_list_loop(const InstanceSet& set, InstanceDrawContext& ctx, const ShapeItem& item,
                            uint32_t mask) {
    // 0x80095f50..0x80095fb8
    const VisibleList& list = view_visible_list(set, ctx);
    const VisibleEntry* entries = list.entries;
    if (entries == nullptr) return;
    const int32_t count = list.count;
    if (count < 1) return;
    const uint32_t instance_mask = mask & 0xffff;
    const uint32_t view_bit = 1u << (ctx.view_index & 31);
    uint32_t location = LocationWord::kNone;
    int32_t drawn = 0;
    for (int64_t k = 0; k < (int64_t)(uint32_t)count; ++k) {
        // 0x80095fcc..0x80095fe8
        const VisibleEntry& e = entries[k];
        if ((e.visibility_mask & view_bit) == 0 || (e.unk_20 & instance_mask) != 0) continue;
        // 0x80095fec, 0x800961d8..0x80096214
        if (drawn == 0 && !first_instance_setup(ctx, item, location)) return;
        instance_uniform_bind(ctx, *uniform_object_from_handle(e.unk_00), e.slot, location);
        // 0x80096124..0x800961b4, 0x80096d64..0x80096dc4: the LOD's list
        const uint32_t lod = e.lod;
        const DrawModel& model = *item.model;
        const auto& shape = static_cast<const InstancedShapeResource&>(*item.shape);
        if (model.blocks_per_view_function != kModelShapeItemCount) model_blocks_per_view(&model);
        if (lod < shape.lod_count) {                                      // b.hs -> 0x800961b8
            command_call_list(ctx.job->command_buffer, &shape.lod_draw_lists[lod].command_list);
            ctx.triangle_count = add_triangles(ctx.triangle_count, shape.lod_draw_lists[lod].triangle_count);
        }
        drawn = drawn + 1;                                                // 0x800961c0
    }
}

// ==== draw_occlusion_gated_b 0x800955a0: the index and the dispatch ==================================================

/// The drawer index from the job: the path bits kStoredList, kGateA and bit 9 of path_flags & draw_flags, the
/// context's flags 8 and 16..18, the pass's queue bit 0, and (with the context's flag 6) LOD 0's precompiled list
/// being valid. LOD 0's list, not the record's LOD (0x800955dc: [SR+0x638] + 0x58).
uint32_t drawer_index(const ShapeItem& item, const DrawContext& ctx, uint32_t draw_flags) {
    const uint32_t queue_flags = ctx.pass->queue_flags;                   // 0x800955d0 [[ctx+0x18]+0xa]
    const uint32_t flags = ctx.flags;                                     // 0x800955c8
    uint64_t precompiled = 0;                                             // 0x80096d0c
    if (flags >> InstanceContextFlag::kPrecompiledBit & 1)                // tbz w10, #6
        precompiled = (uint64_t)(item.shape->lod_draw_lists[0].flags & LodDrawList::kValid)
                      << DrawerIndex::kPrecompiledShift;                  // ubfiz #3, #1
    const uint32_t path = draw_flags & item.path_flags;                   // 0x80095618
    uint32_t context = (flags >> DrawerIndex::kContextBit8Shift) & DrawerIndex::kContextBit8;
    context = (context & ~DrawerIndex::kPassQueueBit0) |
              ((queue_flags & 1u) << DrawerIndex::kPassQueueBit);         // bfi #5, #1
    const uint32_t selects = ((flags >> DrawerIndex::kMaskSel20Shift) & DrawerIndex::kMaskSel20) |
                             ((flags >> DrawerIndex::kMaskSel40Shift) & DrawerIndex::kMaskSel40) |
                             ((flags >> DrawerIndex::kMaskSel80Shift) & DrawerIndex::kMaskSel80);
    const uint64_t stored = (path >> PathFlag::kStoredListBit) & 1;       // ubfx #4, #1
    const uint64_t gate = (path & PathFlag::kGateA) ? DrawerIndex::kGateA : 0;      // tst #8; csel
    const uint64_t bit9 = (path & kPathBit9) ? DrawerIndex::kPathBit9 : 0;          // tst #0x200; csel
    return (uint32_t)(((precompiled | stored) | gate) | bit9 | (context | selects));
}

/// The dispatch: the table entry (a pointer to member of X; X re-based by adjust >> 1, its vtable read with
/// kVirtual), the mask (the context's instance mask, 1 for 0), then the inlined drawers by address, else the call.
/// Every entry's adjust is 0 (C), so X is the set itself on the inlined paths.
void draw_occlusion_gated_b(const ShapeItem& item, InstanceDrawContext& ctx, uint32_t lod, uint32_t draw_flags,
                            const DrawerEntry* table) {
    // 0x800955c4..0x80095688, 0x80096d14..0x80096d1c
    const uint32_t index = drawer_index(item, ctx, draw_flags);
    const InstanceSet* set = instance_set_from_handle(item.model->unk_48);   // 0x8009560c..0x80095614
    const DrawerEntry& entry = table[index];                              // ldp x5, x8
    const int64_t this_adjust = entry.adjust >> 1;                        // add x0, x18, x8, asr #1
    uint64_t function = entry.function;
    if (entry.adjust & DrawerEntry::kVirtual) function = instance_set_virtual_drawer(set, this_adjust, function);
    const uint32_t mask = ctx.instance_mask != 0 ? ctx.instance_mask : 1u;   // csinc w4, w10, wzr, ne
    // 0x80095688..0x80095f4c, 0x80096290..0x800962b8: the inlined drawers, else the tail call
    if (function == kDrawVisibleListGated) {
        draw_visible_list_gated(*set, ctx, item, mask);
    } else if (function == kDrawVisibleListQueried) {
        draw_visible_list_queried(*set, ctx, item, mask);
    } else if (function == kDrawVisibleListLoop) {
        draw_visible_list_loop(*set, ctx, item, mask);
    } else {
        instance_set_drawer_call(function, set, this_adjust, &ctx, &item, lod, mask);   // br x5
    }
}

}  // namespace hr::port::render
