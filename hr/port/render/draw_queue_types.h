// UNVERIFIED (line verification pending; tested by emulation: hr/port/tests/draw_queue_build, hr/port/tests/pass_jobs)
// The plain-struct inputs of the draw queue build (f_800738e0, render/draw_queue_build.h) and the job cut / claim
// (render/pass_jobs.h). Each struct mirrors the fields these functions read or write of one engine object; a field's
// engine offset is in its trailing comment. The records and items are region E2's (render/cull_cpu_shapes_types.h).
// Owners: "game logic" (from a capture), "port" (written by another port), "reset" (zeroed each frame by
// job_list_reset 0x80671890: 0x80671900..0x80671934, 0x8067199c..0x806719a0, and the run counter +0x3c84).
//
// The engine's atomics (ldadd / ldaddal / ldset) are plain read-modify-writes here: the ports run on one thread.
#pragma once

#include <cstdint>

#include "port/render/cull_cpu_shapes_types.h"
#include "port/render/job_record_types.h"

namespace hr::port::shadow {
struct CascadePassKey;
}

namespace hr::port::render {

/// A view's pass queue (0x100 bytes at V + 0x1d8 + 0x100·q; q is ShapeQueue). The same object as render_job_record's
/// DrawQueue (x0) and shadow::PassQueue.
struct ViewQueue {
    uint8_t flags = 0;                    // +0x08: see QueueFlag (bits 0, 1 written by draw_queue_finish; bit 5 read)
    uint8_t item_bit = 0;                 // +0x09: the ShapeListItem::unk_28 bit QueueFlag::kKeyBit45 tests (& 31)
    int32_t sort_mode = 0;                // +0x0c: from QueueLayer::sort_modes (view_queues_gather); see SortMode
    uint32_t required_mask = 0;           // +0x10: job entries only when the key's item mask has no bit outside it
    uint32_t present_mask = 0;            // +0x14: |= each record's mask
    uint32_t item_bits = 0;               // +0x18: |= each record's ShapeListItem::unk_10
    uint32_t registered_mask = 0;         // +0x1c: |= a registered pass key's item mask (render_pass_desc_init, when
                                          // the key's pass flags bit 0); copied into the key's +0x4c
    ShapeListRecord** records = nullptr;  // +0x20: the records (port: cull_cpu_shapes region E2); sorted here
    int32_t capacity = 0;                 // +0x28: a count above it only spins an inlined assert (no effect)
    int32_t record_count = 0;             // +0x2c
};

/// ViewQueue::sort_mode (draw_queue_finish 0x8007410c, 0x8007456c..0x8007483c)
namespace SortMode {
constexpr int32_t kHeapInline = 0;        // the inline heap sort (unrolled by 4)
constexpr int32_t kHeapInline1 = 1;       // the inline heap sort
constexpr int32_t kHeapCallFirst = 2;     // 2, 3, 4: f_835c3d30 (the same heap sort). Others: no sort
constexpr int32_t kHeapCallLast = 4;
}  // namespace SortMode

/// A material group (8 bytes, MaterialGroups::entries)
struct MaterialGroup {
    float depth = 0;           // +0x0: the largest ShapeListModelView::unk_60 + radius of the group's records
    uint16_t min_key = 0;      // +0x4: the smallest sort key >> 48 of the group's records
    uint16_t index = 0;        // +0x6: the group's index (the records' sub_index)
};

/// The view's material groups (V + 0x7d8; f_80073410)
struct MaterialGroups {
    ViewQueue* first = nullptr;           // +0x08 (U: which queue; game logic)
    ViewQueue* second = nullptr;          // +0x10
    int32_t count = 0;                    // +0x18: the groups (written: reset, then counted)
    int32_t capacity = 0;                 // +0x1c: of list
    MaterialGroup** list = nullptr;       // +0x20: the groups in sort order
    uint32_t entry_limit = 0;             // +0x28: an index at or past it uses entry 0
    MaterialGroup* entries = nullptr;     // +0x30
};

/// A view of the layer (0x830 bytes, QueueLayer::views)
struct QueueView {
    uint16_t index = 0;                       // +0x000: the model's view block index (material_groups_build)
    ViewQueue queues[ShapeQueue::kCount];     // +0x1d8 + 0x100·q (counts: port, cull_cpu_shapes)
    MaterialGroups groups;                    // +0x7d8
    uint8_t flags = 0;                        // +0x810: bit 1 from LayerConfig::flags bit 13
    static constexpr uint8_t kConfig13 = 1u << 1;
};

/// [[L+0x3270]+0x1b70] (game logic)
struct LayerConfig {
    uint32_t flags = 0;   // +0x18: bit 13 into QueueView::flags bit 1
    static constexpr int kViewFlagShift = 12;
};

/// A job entry (0x28 bytes, JobList::entries): one render_job_record call
struct JobEntry {
    const void* pass = nullptr;           // +0x00: x4, the pass object P (render_job_record's RenderPass): a view
                                          // element (shadow::ViewElement) or a probe set's pass (render/pass_setup_types.h)
    ViewQueue* queue = nullptr;           // +0x08: x0
    const shadow::CascadePassKey* key = nullptr;   // +0x10: x3, the pass key (engine layout, 0xc0)
    QueueRange range;                     // +0x18: x5 = &range
    uint32_t hint = 0;                    // +0x20: the cost hint (JobHintMode); read only by the scheduler's sort of
                                          // the pointer list, which nothing else reads (see render/pass_jobs.h)
};

/// The layer's job list (L + 0x3b15 .. L + 0x3c84)
struct JobList {
    uint8_t unk_3b15 = 0;          // +0x3b15: bit 6: job entries on (render_pass_desc_init's extra gate only)
    uint8_t unk_3b19 = 0;          // +0x3b19: bit 1: job entries on
    uint64_t job_list = 0;         // +0x3c08: != 0: job entries on; render_job_record's x2
    uint32_t entry_limit = 0;      // +0x3c10: an entry index at or past it uses entry 0
    JobEntry* entries = nullptr;   // +0x3c18
    uint32_t entry_counter = 0;    // +0x3c20 (reset)
    int32_t pointer_counter = 0;   // +0x3c28 (reset): the jobs the scheduler runs
    int32_t pointer_limit = 0;     // +0x3c2c
    JobEntry** pointers = nullptr; // +0x3c30
    uint32_t records_per_job = 0;  // +0x3c38
    int32_t max_jobs = 0;          // +0x3c3c
    int32_t run_counter = 0;       // +0x3c84 (reset): the scheduler's claims
    static constexpr int kJobsOnBit3b15 = 6;
    static constexpr int kJobsOnBit3b19 = 1;
};

/// A layer L ([M+0x38][i]; render_pass_desc_init's pipeline, shadow::Pipeline)
struct QueueLayer {
    uint32_t unk_3200 = 0;                    // +0x3200: bit 12 cleared when the views are gathered
    const LayerConfig* config = nullptr;      // +0x3270 -> +0x1b70
    uint32_t view_limit = 0;                  // +0x3278: a view index at or past it uses view 0
    QueueView* views = nullptr;               // +0x3280
    uint8_t view_count = 0;                   // +0x32a2: the views to gather
    uint8_t sort_modes[ShapeQueue::kCount] = {};   // +0x32a6 + q: ViewQueue::sort_mode by queue (game logic)
    int32_t list_count = 0;                   // +0x32b0 (reset): the queues listed (also past list_capacity)
    int32_t list_capacity = 0;                // +0x32b4
    ViewQueue** list = nullptr;               // +0x32b8: the non-empty queues, sorted by count, largest first
    int32_t view_claims = 0;                  // +0x32e0 (reset)
    int32_t views_done = 0;                   // +0x32e4 (reset)
    int32_t queue_claims = 0;                 // +0x32e8 (reset)
    int32_t queues_done = 0;                  // +0x32ec (reset)
    JobList jobs;
    static constexpr uint32_t kViewsPending = 1u << 12;   // unk_3200
};

/// The manager M (f_800738e0's x0; [[g_84ca9cc0]])
struct QueueManager {
    int32_t layer_count = 0;               // +0x30
    QueueLayer* const* layers = nullptr;   // +0x38
    uint32_t setup_started = 0;            // +0x20c: bit i: layer i's setup claimed
    uint32_t setup_done = 0;               // +0x210: bit i: layer i's setup done
    uint32_t views_done = 0;               // +0x218: bit i: layer i's views gathered
};

}  // namespace hr::port::render
