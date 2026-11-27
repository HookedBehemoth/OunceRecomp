// Verified against 0x8366c1d0 .. 0x8366c580 (with cube_sphere_in, the same instructions as 0x8009fbe0 .. 0x8009fc5c),
//   0x8366cb40 .. 0x8366cdb0, 0x8366cdc0 .. 0x8366d050, 0x8366d170 .. 0x8366d20c by line on 2026-11-27: 0 deviations
//   fixed (on the literal form, hr/port/model_cube_cull.{h,cpp}, hr/port/ccs_query_records.{h,cpp} and
//   hr/port/cull_visible.{h,cpp} (cull_visible_list_add); this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   Checked: both cull_query_result_read calls pass a3 = u2 (w25, also the first); the result word fp-8 / sp+8 is
//   zeroed once before the loop and cull_query_result_read always stores it (0x8356ae94), so the per-call 0 is the same.
//
// Translation unit: 0x8366c1d0..0x8366d20c: model_cube_cull, 12 functions on cull_query_rotate and
// cull_query_rotate_pair (neighbours), 2 functions on cull_visible_list_add (cull_query_block_alloc 0x8366d570 lies
// past it). Likely original unit (I): the model culler's per-view bookkeeping (the cube faces' cull, the occlusion
// query records, the visible list), the tail of the template unit that holds cull_model_views_* just below.
//
// model_cube_cull(model, set, box) (237 instructions) is the default model vfunc +0x258: the model against each env
// cube face camera, then a cube record per casting shape. cull_query_rotate (157 instructions) / _pair (165) keep a
// view record's occlusion queries: the previous frame's query block read back into the model's query objects' view
// bits, then the blocks rotated and a new one allocated. cull_visible_list_add (126 call sites, the per-view instance
// culls) appends a visible instance to the view's list.
#pragma once

#include <cstdint>

#include "port/cull/types.h"

namespace hr::port::cull {

// ---- model_cube_cull ----------------------------------------------------------------------------------------------

/// The sphere s (x, y, z, r) against face camera c: in the view (the view columns), not nearer than near - r, not
/// farther than far + r, and the max over the four view planes of n·p - d below r. The same instructions at
/// 0x8366c254..0x8366c2cc (model_cube_cull) and 0x8009fbe0..0x8009fc5c (cull_cpu_shapes).
bool cube_sphere_in(const CubeFaceCamera& c, const float s[4]);

/// model_cube_cull 0x8366c1d0; box: w2 bit 0. 1 when the model went into some face's lists, else 0.
uint32_t model_cube_cull(CubeModel& model, CubeFaceSet& set, bool box, const CubeGlobals& g);

// ---- the occlusion query records ----------------------------------------------------------------------------------

struct GpuMemoryPool;
struct QueryReportSource;

/// A query block (the allocator's record, 0x80 bytes in the engine; port: cull_query_block_alloc, cull/bookkeeping.h;
/// the GPU's reports)
struct QueryBlock {
    uint32_t report_bytes = 0;        // +0x08: slots · 0x20 (the allocator)
    uint16_t slots_per_row = 0;       // +0x0c
    uint8_t unk_0e = 0;               // +0x0e: 1 (the allocator; meaning unknown)
    uint8_t row = 0;                  // +0x0f
    uint8_t state = 0;                // +0x11: bit 0 the report buffer (+0x50) is initialized (kQueryBlockBufferLive)
    uint32_t flag_count = 0;          // +0x18: an index at or past it reads flag 0
    uint8_t* slot_flags = nullptr;    // +0x20: see kQuerySlotIssued
    uint32_t slot_total = 0;          // +0x28: the divisor of QueryRecordTail::result_ratio
    uint32_t issue_frame = 0;         // +0x2c: the frame the block was issued in
    uint64_t report_offset = 0;       // +0x30: the reports' offset in the memory pool
    uint32_t pool_word = 0;           // +0x38: GpuMemoryPool::unk_10c (0 without a memory pool)
    const GpuMemoryPool* memory = nullptr;           // +0x40
    const QueryReportSource* report_source = nullptr;   // +0x48: &pool+0x28 (cull/bookkeeping.h QueryPool)
};
constexpr uint8_t kQueryBlockBufferLive = 1u << 0;   // QueryBlock::state
constexpr uint8_t kQuerySlotIssued = 1u << 0;   // QueryBlock::slot_flags: the slot's query was issued
constexpr uint32_t kQueryReadbackLatency = 2;   // a block is read back two frames after it was issued

/// The record's words +0x20..+0x3f (T+0x70..+0x8f for the model-level record), beside InstanceViewRecord
struct QueryRecordTail {
    uint64_t previous_block = 0;      // +0x20: the previous frame's block (a handle, as InstanceViewRecord::query_block)
    uint32_t previous_slot_count = 0; // +0x2c
    uint64_t result_sum = 0;          // +0x30: the sum of the results
    float result_ratio = 0;           // +0x38: the sum / QueryBlock::slot_total
    uint32_t readback_frame = 0;      // +0x3c: the frame of the read-back
};

/// A query object of the model (model_query_object's result)
struct QueryObject {
    uint32_t passed_views = 0;        // +0x24: the view bits whose query passed
    uint32_t passed_views_second = 0; // +0x28: the view bits of the second slot's
};

struct QueryPool;
struct QueryAllocGlobals;
struct BookkeepingHooks;

/// The system values the bookkeeping reads
struct QueryGlobals {
    uint32_t frame = 0;               // w[[g_84ca6db8]+0xc]: the frame counter ([g_84ca6db8] = &g_84e9fc78)
    QueryPool* pool = nullptr;        // [[g_84cb5640]] = [g_84ea2cc8]: g_84ea2cc8 holds the pool pointer (cull_cpu_shapes
                                      // 0x8009e658..0x8009e660 loads it twice; cull/bookkeeping.h)
    const QueryAllocGlobals* alloc = nullptr;   // the allocator's system values (cull/bookkeeping.h)
    BookkeepingHooks* hooks = nullptr;          // the NVN procs and thread queries of the bookkeeping
};

/// Hook (virtual, [[model]+0x1e8] called with the model): the model's query object count
int32_t model_query_count(const void* model);

/// Hook (virtual, [[model]+0x1f0] called with (model, j)): the model's query object j
QueryObject* model_query_object(const void* model, int32_t j);

/// Hook: the block a handle (InstanceViewRecord::query_block / QueryRecordTail::previous_block) names, or null for 0
const QueryBlock* query_block_from_handle(uint64_t handle);

/// Hook: the handle of a block (its engine address; the inverse of query_block_from_handle). The blocks come from
/// query_block_alloc (cull/bookkeeping.h), which cull_query_rotate calls; query_result_read reads their reports.
uint64_t query_block_handle(const QueryBlock& b);

/// cull_query_rotate 0x8366cb40 (pair false) / cull_query_rotate_pair 0x8366cdc0 (pair true) on the record q and its
/// tail x for the view
void cull_query_rotate(const void* model, InstanceViewRecord& q, QueryRecordTail& x, uint32_t view, int32_t count,
                       bool pair, const QueryGlobals& g);

// ---- the visible list ---------------------------------------------------------------------------------------------

/// A visible list entry (0x28 bytes in the engine)
struct VisibleEntry {
    uint64_t unk_00 = 0;            // +0x00: Instance::unk_10
    uint64_t unk_08 = 0;            // +0x08: Instance::unk_90 with InstanceFlag::kEntryFrom90, else 0
    uint64_t query_block = 0;       // +0x10: the record's InstanceViewRecord::query_block
    uint32_t query_slot_count = 0;  // +0x18: the record's InstanceViewRecord::query_slot_count
    uint32_t visibility_mask = 0;   // +0x1c: the record's mask
    uint32_t unk_20 = 0;            // +0x20: Instance::unk_80
    uint16_t slot = 0;              // +0x24: ((unk_88 >> 2) & 3) · unk_84 + (unk_88 & 3), the instance's buffer slot (I)
    uint8_t lod = 0;                // +0x26: the record's LOD
};

/// A view's visible list header ([[model+0x48]+0x38] + 0x10·view)
struct VisibleList {
    int32_t count = 0;                    // +0x00 (ldrsw)
    VisibleEntry* entries = nullptr;      // +0x08: the arena's cursor; null: count only
};

/// cull_visible_list_add 0x8366d170 (L, I, view, mask, lod)
void cull_visible_list_add(VisibleList& list, const Instance& inst, int32_t view, uint32_t mask, uint8_t lod);

}  // namespace hr::port::cull
