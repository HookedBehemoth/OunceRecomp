// render_job_record's record loop clone for job mask 0x80 (record_loop_helper.h)
#include "port/render/record_loop_helper.h"

namespace hr::port::render {

namespace {

constexpr int kReportSlotShift = 5;   // a query report slot is 32 bytes

}  // namespace

void record_loop_helper(InstanceDrawContext& ctx, const QueueRecord* const* records, int32_t count, uint32_t item_mask,
                        uint32_t draw_flags, const RecordLoopDefaults& defaults, const HelperLoopDefaults& more) {
    if (count < 1) return;                                                   // 0x80085d6c
    const int64_t end = (int64_t)(uint32_t)count;
    int64_t i = 0;
    while (true) {
        // 0x80085d88..0x80085da4: the record's pass
        const QueueRecord& record = *records[i];
        if ((record.pass_mask & item_mask) == 0) {
            ++i;                                                             // 0x80085d98
            if (i == end) return;
            continue;
        }
        // 0x80085da8..0x80085dd4, 0x80087038..0x800870ec: the state group and class
        const uint32_t state = record.state;
        const uint32_t group = state >> RecordState::kGroupBit & 1;
        if ((int32_t)group != (int32_t)ctx.state_group) bind_state_group(ctx, record, group);   // 0x80085db8 -> 0x80085f48
        uint32_t state_class = state & RecordState::kClassMask;
        if (ctx.state_class_mask & record.pass_mask) {                       // 0x80085dc4
            if (state >> RecordState::kClassAdjustBit & 1)                   // 0x80087038 tbnz #0xa
                state_class |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;   // 0x800870dc
            else state_class |= StateClass::kUnadjusted;                     // 0x8008703c
        }
        if (ctx.state_class != (uint8_t)state_class) bind_state_class(ctx, record, state_class);   // 0x80085dd0 -> 0x80086054
        // 0x80085dd8..0x80085e20, 0x80086b4c..0x80086b60, 0x800873ac..0x800873c0: the model's block list, count, base
        const ShapeItem& item = *record.item;
        const uint32_t view = ctx.view_slot;
        const DrawModel& model = *item.model;
        ViewBlockList* blocks = model.view_block_lists[view];
        uint32_t per_view;
        if (model.blocks_per_view_function == defaults.blocks_per_view_function) per_view = model.blocks_per_view;
        else if (model.blocks_per_view_function == more.blocks_per_view_function) per_view = model.unk_c8;
        else per_view = model_blocks_per_view(&model);
        const uint32_t base = model.view_block_bases[view];                  // 0x80085e1c
        const uint32_t shape_index = item.shape_index;                       // 0x80085e18
        // 0x80085e24..0x80085e60, 0x800870b4..0x800870d8: the counter reset, then X+0x28
        if (blocks != nullptr && model.unk_48 == 0) {
            command_reset_counter(ctx.job->command_buffer);
            blocks->unk_28 = ctx.unk_4c;                                     // 0x80085e5c
        }
        ++i;                                                                 // 0x80085e64
        // 0x80085e74..0x80085ea0, 0x80086ab0..0x80086abc, 0x80086b90..0x80086ba0: the draw
        const uint32_t lod = record.state >> RecordState::kLodShift & RecordState::kLodMask;
        if (item.drawer == defaults.item_drawer) draw_occlusion_helper(item, ctx, lod, draw_flags);   // 0x80085ea0
        else item_draw_self(&item, &ctx, lod, draw_flags);                   // [g_84cb5d50] inline, else 0x80086b9c
        // 0x80085ea4..0x80085f44, 0x80087050..0x800870b0: the query report
        if (blocks != nullptr && model.unk_48 == 0) {
            const uint32_t index = per_view * view + shape_index + base;     // 0x80085ebc madd, 0x80085ec4
            uint32_t dirty = (uint32_t)blocks->unk_0c * blocks->unk_0f + index;   // 0x80085ecc madd
            if (!(dirty < blocks->dirty_count)) dirty = 0;                   // 0x80085ed8 b.hs -> 0x80087050
            blocks->dirty[(int64_t)(int32_t)dirty] |= ViewBlockList::kDirty; // sxtw
            const uint64_t cmd = ctx.job->command_buffer;
            const uint64_t address = block_buffer_gpu_address(&blocks->buffer);   // 0x80085f04
            const uint32_t block = (uint32_t)blocks->unk_0c * blocks->unk_0f + index;   // 0x80085f14
            command_report_counter(cmd, address + ((uint64_t)block << kReportSlotShift));
        }
        if (i == end) return;                                                // 0x80085d9c (0x80086694)
    }
}

}  // namespace hr::port::render
