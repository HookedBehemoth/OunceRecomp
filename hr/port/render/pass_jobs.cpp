// The job cut and claim; the overview is in render/pass_jobs.h. Instruction references are f_80492e10's first copy
// (0x80492edc..0x80492fd8, B0..B11, B49, B53).
#include "port/render/pass_jobs.h"

#include <bit>
#include <climits>
#include <cmath>

#include "port/math/a64_arith.h"
#include "port/shadow/types.h"

namespace hr::port::render {

namespace {

constexpr uint32_t kTenthBits = 0x3dcccccdu;   // g_83e60fb4: 0.1f

uint32_t udiv_a64(uint32_t a, uint32_t b) { return b == 0 ? 0 : a / b; }
int32_t sdiv_a64(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}
uint32_t fcvtzu_w(float v) {
    if (std::isnan(v) || v <= -1.0f) return 0;
    if (v >= 4294967296.0f) return 0xffffffffu;
    return v < 0.0f ? 0u : (uint32_t)v;
}

}  // namespace

void queue_jobs_cut(JobList& jobs, const void* pass, ViewQueue* queue, const shadow::CascadePassKey* key) {
    // B0..B3: the gates
    if (jobs.job_list == 0) return;                                            // cbz
    if (!((jobs.unk_3b19 >> JobList::kJobsOnBit3b19) & 1)) return;            // tbz #1
    if ((key->item_mask & ~queue->required_mask) != 0) return;                 // bics
    uint32_t n = udiv_a64((uint32_t)queue->record_count, jobs.records_per_job);
    n = (int32_t)n < jobs.max_jobs ? n : (uint32_t)jobs.max_jobs;             // csel lt
    if (n == 0) return;                                                        // cbz
    // B4, B5
    int32_t count = queue->record_count;                                       // w19
    const int32_t total = queue->record_count;                                 // w3
    const int32_t last = (int32_t)(n - 1);                                     // subs w16, w15, #1
    if ((int64_t)(int32_t)n - 1 < 0) return;                                   // b.lt
    const int32_t chunk = sdiv_a64(total, (int32_t)n);
    const int32_t remainder = (int32_t)((uint32_t)total - (uint32_t)chunk * n);   // msub
    count = sdiv_a64(count, (int32_t)n);
    // B6..B11
    int32_t start = 0;                                                         // w18
    for (int32_t j = 0; j < (int32_t)n; ++j) {                                 // cmp w17, w15; b.lt
        const int32_t extra = last == j ? remainder : 0;                       // csel eq
        count = (int32_t)((uint32_t)extra + (uint32_t)count);
        uint32_t e = jobs.entry_counter;                                       // ldadd
        jobs.entry_counter = e + 1;
        if (!(e < jobs.entry_limit)) e = 0;                                    // csel lo
        JobEntry& entry = jobs.entries[(int32_t)e];                            // smaddl
        entry.pass = pass;
        entry.queue = queue;
        entry.key = key;
        entry.range.start = start;
        entry.range.count = count;
        const uint32_t mode = key->job_hint_mode;                              // ldr w21, [x14, #0xbc]
        uint32_t hint;
        if (mode == JobHintMode::kTimes10) {
            hint = ((uint32_t)count + ((uint32_t)count << 2)) << 1;            // B49
        } else if (mode == JobHintMode::kTenth) {
            hint = fcvtzu_w(a64::fmul((float)count, std::bit_cast<float>(kTenthBits)));   // B53: scvtf; fmul
        } else if (mode == JobHintMode::kHalf) {
            hint = (uint32_t)((int32_t)((uint32_t)count + ((uint32_t)count >> 31)) >> 1);   // add lsr #31; asr
        } else {
            hint = (uint32_t)count;
        }
        entry.hint = hint;
        const int32_t p = jobs.pointer_counter;                                // ldadd
        jobs.pointer_counter = (int32_t)((uint32_t)p + 1u);
        if (p < jobs.pointer_limit) jobs.pointers[p] = &entry;                 // b.ge; sxtw
        start = (int32_t)((uint32_t)count + (uint32_t)start);
    }
}

// job_scheduler 0x800813ec..0x80081418, 0x80083004, 0x80081524..0x80081544
const JobEntry* job_next(JobList& jobs) {
    int32_t idx = jobs.run_counter;                                            // ldadd w9, w27
    jobs.run_counter = (int32_t)((uint32_t)idx + 1u);
    if (idx >= jobs.pointer_counter) return nullptr;                           // b.ge
    if ((uint32_t)idx >= jobs.entry_limit) idx = 0;                            // b.hs -> 0x80083004
    return &jobs.entries[idx];                                                 // smaddl w27
}

}  // namespace hr::port::render
