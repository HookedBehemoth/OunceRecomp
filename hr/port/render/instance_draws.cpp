// Verified against 0x836a9000..0x836b7fe0 and 0x80523890..0x80523cb4 by line on 2026-11-27: 0 deviations fixed (the
//   method and the emulated comparison: render/instance_draws.h).
//
// The per-instance draws 0x836a9000..0x836b7fe0 and 0x80523890 (render/instance_draws.h: the key's parts, the
// proof). One template over the key; the parts are `if constexpr`. The addresses in the section comments are those
// of key 3 (0x836a9000: gate + list), key 4 (0x836a91b0: the instance's conditional), key 8 (0x836a9a90: the query
// conditional), key 16 (0x836aac50: kMaskSel40) and key 48 (0x836b2b70: kMaskSel40 | kMaskSel80), where a part is
// theirs. Exactness: the indices u32 (madd), the slot flag's index sign-extended (sxtw) and 0 at or past flag_count
// (b.lo / csel), the report address (u64)(u32) slot << 5, the instance conditional's base slot a 64-bit product
// (umull), the LOD signed (b.ge, smaddl). The command buffer: the resets and reports use the job argument's
// (x1 +0xd8), the render enables the context's job's (ctx+0x28 +0xd8). Each NVN call is one hook (its inline form,
// cmd+0x10 = 1 then the words when w[[g_84ca2dd8]] != 0 and they fit, else the pfn, is the hook's).
#include "port/render/instance_draws.h"

#include <array>
#include <cstddef>
#include <utility>

#include "port/render/job_record.h"
#include "port/render/occlusion_gated_draw.h"
#include "port/render/shape_lod_draw.h"

namespace hr::port::render {

namespace {

int32_t add_triangles(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }

// ==== the query report 0x836aad04..0x836aad7c (key 16), 0x836b2c7c..0x836b2d6c (key 48) ==============================

/// The report of the draw into the query block's slot `index` (+ the block's base slots_per_row · row): the slot's
/// flag byte marked (an index at or past flag_count marks byte 0), then ReportCounter at the slot's 32-byte report
/// with the job argument's command buffer (read before the address call; the block's fields re-read after it)
void query_report(const JobHolder* job, QueryReportBlock& block, uint32_t index) {
    uint32_t flag = (uint32_t)block.slots_per_row * block.row + index;    // madd
    uint8_t* flags = block.slot_flags;
    flag = flag < block.flag_count ? flag : 0u;                           // cmp; csel lo
    flags[(int64_t)(int32_t)flag] |= QueryReportBlock::kSlotIssued;       // ldrb / strb [x, w, sxtw]
    const uint64_t cmd = job->command_buffer;                             // ldr [x1+0xd8]
    const uint64_t base = block_buffer_gpu_address(&block.buffer);        // nvnBufferGetAddress
    const uint32_t slot = (uint32_t)block.slots_per_row * block.row + index;   // madd (re-read)
    command_report_counter(cmd, base + ((uint64_t)slot << kReportShift));      // add x2, x0, x8, lsl #5
}

// ==== the instance's conditional 0x836a91fc..0x836a92e0 (key 4) =====================================================

/// kPassQueueBit0 without kMaskSel20: unless the context's conditional is this block at report 0, the conditional
/// render reset (SetRenderEnable(1) when one is set), then: no block: (null, -1) stored; the block's bit for the
/// view slot clear: nothing stored (the render stays enabled, the context keeps its old block); else
/// SetRenderEnableConditional on the block's first report (slots_per_row · row) and (block, 0) stored
void instance_conditional(InstanceDrawContext& ctx, const InstanceConditionalBlock* block) {
    const QueryReportBlock* current = ctx.conditional_block;             // ldr [x19+0xc0]
    const int32_t current_index = ctx.conditional_index;                 // ldr w [x19+0xc8]
    if (block == current && current_index == 0) return;                  // cmp; ccmp w9, #0, #0, eq; b.eq
    if (current != nullptr) command_set_render_enable(ctx.job->command_buffer, kRenderEnable);   // cbz x8
    int32_t index = InstanceDrawContext::kNoConditionalIndex;            // mov w8, #-1
    if (block != nullptr) {                                              // cbz x23
        if (!(((uint32_t)block->near_views >> (ctx.view_slot & 31)) & 1)) return;   // lsr w (mod 32); tbz #0
        const uint64_t cmd = ctx.job->command_buffer;                    // ldr [[x19+0x28]+0xd8] (before the address)
        const uint64_t base = block_buffer_gpu_address(&block->buffer);  // pfn slot 0x84d674a8
        const uint64_t first = (uint64_t)block->row * (uint64_t)block->slots_per_row;   // umull x8, w8, w9
        command_set_render_enable_conditional(cmd, kConditionalRenderMode, base + (first << kReportShift));
        index = 0;                                                       // mov w8, wzr
    }
    ctx.conditional_block = block;                                       // str x23, [x19+0xc0]
    ctx.conditional_index = index;                                       // str w8, [x19+0xc8]
}

// ==== the query conditional 0x836a9ae4..0x836a9bc0 (key 8) ==========================================================

/// kMaskSel20: unless the context's conditional is this block at `index`, the conditional render reset
/// (SetRenderEnable(1) when one is set), then SetRenderEnableConditional on the block's report `index` and
/// (block, index) stored; no block: (null, -1) stored. (The queried keys' null-block path is a separate copy,
/// 0x836b59c8.. in key 56, with the same events: the compare against the computed index, the enable, (null, -1).)
void query_conditional(InstanceDrawContext& ctx, const QueryReportBlock* block, uint32_t index) {
    const QueryReportBlock* current = ctx.conditional_block;             // ldr [x19+0xc0]
    if (block == current && (int32_t)index == ctx.conditional_index) return;   // b.ne; ldr w; cmp; b.eq
    if (current != nullptr) command_set_render_enable(ctx.job->command_buffer, kRenderEnable);   // cbz x8
    int32_t stored = InstanceDrawContext::kNoConditionalIndex;           // the null branch: -1
    if (block != nullptr) {                                              // cbz x23
        const uint64_t cmd = ctx.job->command_buffer;                    // ldr [[x19+0x28]+0xd8] (before the address)
        const uint64_t base = block_buffer_gpu_address(&block->buffer);  // pfn slot 0x84d674a8
        const uint32_t slot = (uint32_t)block->slots_per_row * block->row + index;   // madd w8, w9, w8, w25
        command_set_render_enable_conditional(cmd, kConditionalRenderMode, base + ((uint64_t)slot << kReportShift));
        stored = (int32_t)index;
    }
    ctx.conditional_block = block;                                       // str [x19+0xc0]
    ctx.conditional_index = stored;                                      // str w [x19+0xc8]
}

}  // namespace

// ==== the per-instance draw 0x836a9000..0x836a91a8 (key 3), 0x836b2b70..0x836b2e8c (key 48) ========================

template <uint32_t K>
void instance_draw(const ShapeItem& item, const JobHolder* job, InstanceDrawContext& ctx, const InstanceDrawCall& call) {
    using Key = InstanceDrawKey<K>;
    // ---- 0x836a9000..: the gate (its result unused; the shape read after it) ----
    if constexpr (Key::kGate) occl_gating_a(item.occlusion_query, job, ctx.view_slot, call.index);
    const auto& shape = static_cast<const InstancedShapeResource&>(*item.shape);   // ldr [x0+0x68]
    const uint32_t shape_index = item.shape_index;                        // ldrh [x0+0x18] (kIndexed)
    const uint32_t view_slot = ctx.view_slot;                             // ldrb [x2+0x38] (kIndexed)
    const uint32_t per_view = model_blocks_per_view(item.model);          // blr [[M]+0x1e8], always
    if (call.lod >= (int32_t)shape.lod_count) return;                     // cmp w, w8; b.ge
    const uint32_t index = per_view * view_slot + shape_index;            // madd (used by kIndexed only)
    (void)index;

    // ---- the conditional before the draw ----
    QueryReportBlock* query = nullptr;
    if constexpr (Key::kQueryConditional || Key::kQueried) query = query_report_block_from_handle(call.query_block);
    if constexpr (Key::kQueried) {
        if (query != nullptr) {                                           // cbz x22 (key 16 / 48)
            // ---- 0x836aaca8..0x836aace8 (key 16), 0x836b2bd0..0x836b2c78 (key 48): resets, unk_28 ----
            if constexpr (Key::kCounted) command_reset_counter(job->command_buffer);        // [x1+0xd8]
            if constexpr (Key::kCountedOffset) command_reset_counter(job->command_buffer);  // [x1+0xd8] re-read
            if constexpr (Key::kCountedOffset) query->unk_28 = ctx.unk_4c;                  // ldr [x19+0x4c]; str
        }
    }
    if constexpr (Key::kInstanceConditional) {
        instance_conditional(ctx, instance_conditional_block_from_handle(call.conditional_block));
    } else if constexpr (Key::kQueryConditional) {
        query_conditional(ctx, query, index);
    }

    // ---- the draw: the LOD's precompiled list (0x836a9000 key 3) or the LOD mesh (0x836a91b0 key 4) ----
    if constexpr (Key::kList) {
        command_call_list(job->command_buffer, &shape.lod_draw_lists[(int64_t)call.lod].command_list);  // smaddl
    } else {
        shape_lod_draw(shape, job, call.lod, 1);                          // draw_shape_lod(shape, job, lod, 1)
    }

    // ---- the reports after the draw (key 16 0x836aad04.., key 48 0x836b2c7c..) ----
    if constexpr (Key::kQueried) {
        if (query != nullptr) {
            if constexpr (Key::kCounted) query_report(job, *query, index);
            if constexpr (Key::kCountedOffset) query_report(job, *query, index + call.query_slot_count);  // add w26
        }
    }

    // ---- the triangles (the list re-read) ----
    ctx.triangle_count = add_triangles(ctx.triangle_count,
                                       shape.lod_draw_lists[(int64_t)call.lod].triangle_count);   // smaddl 0x270
}

// ==== the dispatch: kInstanceDrawFunctions ==========================================================================

namespace {

using InstanceDrawFn = void (*)(const ShapeItem&, const JobHolder*, InstanceDrawContext&, const InstanceDrawCall&);

constexpr uint32_t kFirstTemplateKey = 3;   // keys 0, 1: no function; 2: instance_lod_list_draw

template <uint32_t K>
void instance_draw_entry(const ShapeItem& item, const JobHolder* job, InstanceDrawContext& ctx,
                         const InstanceDrawCall& call) {
    if constexpr (K < kFirstTemplateKey - 1) {
        // keys 0 and 1: the loops draw inline, no function
    } else if constexpr (K == kFirstTemplateKey - 1) {
        instance_lod_list_draw(item, job, ctx, call.lod);
    } else {
        instance_draw<K>(item, job, ctx, call);
    }
}

template <std::size_t... K>
constexpr std::array<InstanceDrawFn, sizeof...(K)> make_draw_table(std::index_sequence<K...>) {
    return {&instance_draw_entry<(uint32_t)K>...};
}

constexpr auto kInstanceDrawTable = make_draw_table(std::make_index_sequence<kInstanceDrawKeys>{});

}  // namespace

uint32_t instance_draw_key_of(uint64_t function) {
    if (function == 0) return kInstanceDrawKeys;
    for (uint32_t k = 0; k < kInstanceDrawKeys; ++k)
        if (kInstanceDrawFunctions[k] == function) return k;
    return kInstanceDrawKeys;
}

void instance_draw_call(uint64_t function, const ShapeItem* item, const JobHolder* job, InstanceDrawContext* ctx,
                        const InstanceDrawCall& call) {
    const uint32_t key = instance_draw_key_of(function);
    if (key >= kInstanceDrawKeys) return;
    kInstanceDrawTable[key](*item, job, *ctx, call);
}

}  // namespace hr::port::render
