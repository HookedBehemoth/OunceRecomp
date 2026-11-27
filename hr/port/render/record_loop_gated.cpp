// draw_occlusion_gated 0x8008d640, the record loop of job mask 0xa0 (record_loop_gated.h)
#include "port/render/record_loop_gated.h"

namespace hr::port::render {

namespace {

constexpr int kReportSlotShift = 5;          // a query report slot is 32 bytes

/// ctx+0xc0 holds the block under the instanced drawers' name (the same engine object)
const QueryReportBlock* as_query_block(const ViewBlockList* blocks) {
    return reinterpret_cast<const QueryReportBlock*>(blocks);
}

}  // namespace

void record_loop_gated(InstanceDrawContext& ctx, const QueueRecord* const* records, int32_t count, uint32_t item_mask,
                       uint32_t draw_flags, const RecordLoopDefaults& defaults) {
    if (count < 1) return;                                                   // 0x8008d67c
    const uint64_t end = (uint64_t)(uint32_t)count;
    for (uint64_t i = 0; i != end;) {
        // 0x8008d6d0..0x8008d6e0, 0x8008f40c: the record's pass
        const QueueRecord& record = *records[i];
        if ((record.pass_mask & item_mask) == 0) { ++i; continue; }
        // 0x8008d6e4..0x8008d6f4, 0x8008efb0..0x8008f0bc: the state group (the conditional render ended first)
        const uint32_t group = (uint32_t)record.state >> RecordState::kGroupBit & 1;
        if ((int32_t)group != (int32_t)ctx.state_group) {
            if (ctx.conditional_block != nullptr || ctx.conditional_index != 0) {
                if (ctx.conditional_block != nullptr) command_set_render_enable(ctx.job->command_buffer, kRenderEnable);
                ctx.conditional_block = nullptr;
                ctx.conditional_index = InstanceDrawContext::kNoConditionalIndex;
            }
            bind_state_group(ctx, record, group);
        }
        // 0x8008d6f8..0x8008d718, 0x8008f324..0x8008f334, 0x8008ea28..0x8008eec0: the state class
        const uint32_t state = record.state;
        uint32_t state_class = state & RecordState::kClassMask;
        if (ctx.state_class_mask & record.pass_mask) {
            if (state >> RecordState::kClassAdjustBit & 1)
                state_class |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;
            else state_class |= StateClass::kUnadjusted;
        }
        if (ctx.state_class != (uint8_t)state_class) bind_state_class(ctx, record, state_class);
        // 0x8008d71c..0x8008d768, 0x8008f208..0x8008f21c: the model's block list, count, base
        const ShapeItem& item = *record.item;
        const uint32_t view = ctx.view_slot;
        const DrawModel& model = *item.model;
        ViewBlockList* blocks = model.view_block_lists[view];
        const uint32_t per_view = model.blocks_per_view_function == defaults.blocks_per_view_function
                                      ? model.blocks_per_view : model_blocks_per_view(&model);
        const uint32_t shape_index = item.shape_index;
        const uint32_t base = model.view_block_bases[view];                  // 0x8008d764
        // 0x8008d76c..0x8008d7ac, 0x8008f438..0x8008f45c: the counter reset, then X+0x28
        if (blocks != nullptr && model.unk_48 == 0) {
            command_reset_counter(ctx.job->command_buffer);
            blocks->unk_28 = ctx.unk_4c;
        }
        // 0x8008d7b0..0x8008d878, 0x8008f414.., 0x8008f460.., 0x8008db7c: the conditional render on the slot
        const uint32_t index = per_view * view + shape_index;                // madd w28
        if ((ctx.state_class_mask & record.pass_mask) &&
            (as_query_block(blocks) != ctx.conditional_block || (int32_t)index != ctx.conditional_index)) {
            if (ctx.conditional_block != nullptr) command_set_render_enable(ctx.job->command_buffer, kRenderEnable);
            int32_t conditional = InstanceDrawContext::kNoConditionalIndex;
            if (blocks != nullptr) {
                const uint64_t cmd = ctx.job->command_buffer;
                const uint64_t address = block_buffer_gpu_address(&blocks->buffer);   // 0x8008d830
                const uint32_t slot = (uint32_t)blocks->unk_0c * blocks->unk_0f + index;
                command_set_render_enable_conditional(cmd, kConditionalRenderMode, address + ((uint64_t)slot << kReportSlotShift));
                conditional = (int32_t)index;
            }
            ctx.conditional_block = as_query_block(blocks);
            ctx.conditional_index = conditional;
        }
        ++i;                                                                 // 0x8008d880
        // 0x8008d890..0x8008d8b0, 0x8008d8b4..0x8008d988 (inlined), 0x8008da40..0x8008da58: the draw
        const uint32_t lod = (uint32_t)record.state >> RecordState::kLodShift & RecordState::kLodMask;
        if (item.drawer == defaults.item_drawer) draw_occlusion_helper(item, ctx, lod, draw_flags);
        else item_draw_self(&item, &ctx, lod, draw_flags);
        // 0x8008d998..0x8008da3c, 0x8008f48c..: the query report
        if (blocks != nullptr && model.unk_48 == 0) {
            const uint32_t slot_index = base + index;                        // 0x8008d9c4
            uint32_t dirty = (uint32_t)blocks->unk_0c * blocks->unk_0f + slot_index;
            if (!(dirty < blocks->dirty_count)) dirty = 0;                   // csel lo
            blocks->dirty[(int64_t)(int32_t)dirty] |= ViewBlockList::kDirty;
            const uint64_t cmd = ctx.job->command_buffer;
            const uint64_t address = block_buffer_gpu_address(&blocks->buffer);
            const uint32_t slot = (uint32_t)blocks->unk_0c * blocks->unk_0f + slot_index;
            command_report_counter(cmd, address + ((uint64_t)slot << kReportSlotShift));
        }
    }
}

}  // namespace hr::port::render
