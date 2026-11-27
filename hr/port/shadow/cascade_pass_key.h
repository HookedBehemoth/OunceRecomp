// Verified against 0x80554440..0x80555c2c (the cascade case's ranges below) by line on 2026-11-27: 0 deviations fixed
// The sun shadow cascade passes' keys and their registration. Spans: render_pass_desc_init 0x80554440 (a
// composition of the cascade indices 1..4: 0x80554440..0x80554564 the queue and key defaults, 0x80554590..0x805545b0
// the cascade case, 0x805545b4..0x805545f8, 0x80555970 the queue index, 0x805550ac..0x80555280, 0x805552e4..
// 0x805552e8, 0x80555308..0x8055530c the registration and the job entries) and pass_key_depth_shadow_cascade
// 0x80555a90..0x80555c28 (f_80555a90, whole).
//
// Translation unit: 0x80554440..0x80555c2c, two functions apart (render_pass_desc_init, f_805559f0,
// f_80555a90). Likely original unit (I): the pipeline's pass descriptor builder (the "Model(...)" pass names).
//
// render_pass_desc_init builds pass index i's key for a view element and registers the pass: when its queue has
// records for the key's item mask and the pipeline enables the index, the key is copied into the view's pass entry
// (the entry is then "on": pass_job_caller calls it) and, with the pipeline's job lists on, the queue's records are
// cut into job entries (render jobs: render_job_record, mask 0 for these keys: render/record_loop_plain.h). Index i
// in 1..4 is the sun shadow cascade k = i - 1. Its key: item mask 1 << k (or 0xf with ModuleFlag::kAllCascades), pass
// byte 8, view index k + 5 (the cascade's PassView, whose cull volume the run path tests), cascade k (the polygon
// offset mode 4 + k), the depth-only program by the pass byte ("Model(DepthShadow/ZOnly)"), the shadow map's size as
// scissor and viewport.
#pragma once

#include <cstdint>

#include "port/shadow/types.h"

namespace hr::port::shadow {

/// The guest addresses the key stores (inputs: image data; the vtables are fixed addresses)
struct PassKeyConstants {
    uint64_t name = 0x83e1754au;           // "Model(DepthShadow/ZOnly)"
    uint64_t mask_vtable = 0;              // [g_84cb5db0] (0x84c2a0c8): +0x10 is stored; its slot +0x10 0x83604070
                                           // returns 0 (= MaskFunctions::gives_zero, [g_84cb5da8])
    uint64_t key_vtable = 0;               // [g_84ca9cf0]: +0x10 is stored
    uint32_t unk_a0 = 0;                   // w[[g_84cb4c38]]
};

/// pass_queue_index: render_pass_desc_init 0x80554470..0x805545f8, 0x80555970 and its copy in pass_job_caller
/// 0x8066891c..0x80668944, 0x80668cbc..0x80668ce0, 0x80668d14..0x80668d34, 0x80668f64 (the same instructions): the
/// view's queue for pass index i (1..4: queue 4)
uint32_t pass_queue_index(int32_t index, uint16_t view_unk_54dc);

/// A queue set of the pipeline (L+0x3280, 0x830 each): the pass queues at +0x1d8 + q << 8
struct QueueSet {
    PassQueue queues[6];
};

/// A job entry (L+0x3c18, 0x28 each)
struct JobEntry {
    ViewElement* view = nullptr;           // +0x00
    PassQueue* queue = nullptr;            // +0x08
    const CascadePassKey* key = nullptr;   // +0x10: &ViewElement::passes[i].key
    int32_t start = 0;                     // +0x18: the first record
    int32_t count = 0;                     // +0x1c: the records
    uint32_t hint = 0;                     // +0x20: the cost hint (JobHintMode)
};

/// The pipeline L (render_pass_desc_init's x0): the fields read here
struct Pipeline {
    uint8_t pass_enable[kPassEntries] = {};   // +0x140 + i: bit 0 register, bit 1 make jobs (kRegister, kJobs)
    uint32_t queue_set_count = 0;          // +0x3278
    QueueSet* queue_sets = nullptr;        // +0x3280
    uint8_t unk_3b15 = 0;                  // +0x3b15: bit 6: job entries on
    uint8_t unk_3b19 = 0;                  // +0x3b19: bit 1: job entries on
    uint64_t job_list = 0;                 // +0x3c08: != 0: job entries on
    uint32_t entry_limit = 0;              // +0x3c10: an entry index at or past it writes entry 0
    JobEntry* entries = nullptr;           // +0x3c18
    uint32_t entry_counter = 0;            // +0x3c20 (ldadd)
    uint32_t pointer_counter = 0;          // +0x3c28 (ldadd)
    int32_t pointer_limit = 0;             // +0x3c2c
    JobEntry** pointers = nullptr;         // +0x3c30
    uint32_t records_per_job = 0;          // +0x3c38
    int32_t max_jobs = 0;                  // +0x3c3c
    static constexpr uint8_t kRegister = 1u << 0;
    static constexpr uint8_t kJobs = 1u << 1;
    static constexpr int kJobsOnBit3b15 = 6;
    static constexpr int kJobsOnBit3b19 = 1;
};

/// pass_key_depth_shadow_cascade 0x80555a90 (A, key, V, k, a4): the cascade k pass key (a4 bit 0: item mask 0x20)
void pass_key_depth_shadow_cascade(const ShadowModule& a, CascadePassKey& key, const ViewElement& view, uint32_t k,
                                   uint32_t a4, const PassKeyConstants& constants);

/// render_pass_desc_init 0x80554440 (L, V, i) for i in 1..4 (the cascade case of its switch)
void render_pass_desc_init_cascade(Pipeline& pipeline, const ShadowModule& a, ViewElement& view, int32_t index,
                                   const PassKeyConstants& constants);

}  // namespace hr::port::shadow
