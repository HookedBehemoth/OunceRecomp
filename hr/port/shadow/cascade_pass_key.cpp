// Verified against 0x80554440..0x805545f8, 0x805550ac..0x8055530c, 0x80555970, 0x80555a90..0x80555c28 by line on 2026-11-27: 0 deviations fixed
// The cascade passes' keys and their registration (render_pass_desc_init's cascade case, f_80555a90); the overview
// and the spans are in shadow/cascade_pass_key.h. Exactness: the integer widths and signedness are the code's (the
// queue set index sign-extended and compared unsigned, udiv / sdiv with A64's results for a zero divisor, the job
// hint's fcvtzu); the conversions are scvtf / ucvtf of the clamped size words; every store in the code's order.
#include "port/shadow/cascade_pass_key.h"

#include <cmath>
#include <cstring>

namespace hr::port::shadow {

namespace {

constexpr uint64_t kQueue1Indices = 0x1f6c27d00ull;   // the indices on queue 1
constexpr uint64_t kQueue5Indices = 0x60;             // indices 5, 6: queue 5 or 0
constexpr int32_t kQueue2Index = 0x10;
constexpr int32_t kQueue3Index = 0x12;
constexpr int32_t kQueue4Below = 5;                   // indices 0..4: queue 4
constexpr uint32_t kSunShadowPassByte = 8;
constexpr uint32_t kCascadeViewBase = 5;              // view index k + 5
constexpr uint32_t kCascadePassKindBase = 9;          // pass kind k + 9
constexpr uint32_t kItemMaskSecondary = 0x20;         // a4 bit 0 (the caller here passes 0)
constexpr uint32_t kItemMaskAll = 0xf;
constexpr uint32_t kNoUnk0c = 0xffff;
constexpr uint32_t kSunShadowStride = 0x15d0;         // (the module's shadows; here an array index)
constexpr uint32_t kFltMaxBits = 0x7f7fffffu, kNegFltMaxBits = 0xff7fffffu;
constexpr uint8_t kUnkB8Set = 0x5a, kUnkB8Clear = 0x5c;
constexpr uint32_t kTenthBits = 0x3dcccccdu;          // 0.1f

float f32(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}
int32_t max0(int32_t w) { return (int32_t)((uint32_t)w & ~(uint32_t)(w >> 31)); }   // bic w, w, w, asr #31
int32_t min0(int32_t w) { return (int32_t)((uint32_t)w & (uint32_t)(w >> 31)); }    // and w, w, w, asr #31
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

uint32_t pass_queue_index(int32_t index, uint16_t view_unk_54dc) {
    if ((uint32_t)index <= 0x20) {                                         // 0x80554470 b.hi
        const uint64_t bit = 1ull << (uint32_t)index;
        if (bit & kQueue1Indices) return 1;
        if (bit & kQueue5Indices) return (view_unk_54dc & ViewElement::kQueue5ForIndices5And6) ? 5u : 0u;
        if ((uint32_t)index == (uint32_t)kQueue2Index) return 2;           // 0x805545d8 (x10 zero-extended)
    }
    const uint32_t q3 = index == kQueue3Index ? 3u : 0u;                   // 0x805545e0..0x805545f4
    return (uint32_t)index < (uint32_t)kQueue4Below ? 4u : q3;             // csel lo
}

/// The cascade's key over the defaults. The item mask selects the records cull_cpu_shapes put in cascade k (each
/// record's pass mask has the bits of the cascades its box passed); the pass flags give the class bind its depth
/// clamp (unless kNoDepthClamp) and bit 19; the shadow (the view's, index clamped to 0) gives the scissor and the
/// viewport from its map size, re-read for the second. The stores are in the code's order (two stores of +0xa0 and
/// +0xa4, +0x10 last 8).
void pass_key_depth_shadow_cascade(const ShadowModule& a, CascadePassKey& key, const ViewElement& view, uint32_t k,
                                   uint32_t a4, const PassKeyConstants& constants) {
    // 0x80555a90..0x80555ab8: the shadow
    const uint32_t v = view.view_slot;
    const uint32_t index = a.shadow_count > v ? v : 0u;                    // csel hi
    const SunShadowPass& f = a.shadows[index];                             // umaddl (kSunShadowStride)
    (void)kSunShadowStride;
    // 0x80555abc..0x80555b94: the fields
    const uint16_t flags = a.flags;
    key.registered_mask = 0;                                               // str wzr, [x1, #0x4c]
    key.unk_28 = 1;
    uint64_t pass_flags = (flags & ModuleFlag::kNoDepthClamp) == 0 ? (KeyPassFlag::kCascadeBase | KeyPassFlag::kDepthClamp)
                                                                   : KeyPassFlag::kCascadeBase;   // csel eq
    pass_flags = (pass_flags & ~(1ull << KeyPassFlag::kBit19)) |
                 (((uint64_t)flags >> ModuleFlag::kKeyBit19Source & 1) << KeyPassFlag::kBit19);   // bfi x13, x11, #19, #1
    const uint32_t cascades = (flags & ModuleFlag::kAllCascades) == 0 ? (1u << (k & 31)) : kItemMaskAll;
    key.view_index = k + kCascadeViewBase;
    key.unk_0c = kNoUnk0c;                                                 // stur x11 (0xffff), [x1, #0xc]
    key.unk_10 = 0;
    key.item_mask = (a4 & 1) ? kItemMaskSecondary : cascades;              // stp w12, w10, [x1]
    key.pass_byte = kSunShadowPassByte;
    key.unk_14 = 2;
    key.unk_3c[0] = 1.0f;
    key.unk_3c[1] = 1.0f;
    key.unk_3c[2] = 1.0f;
    key.unk_3c[3] = 1.0f;
    key.pass_flags = pass_flags;                                           // stp x13, x11, [x1, #0x18]
    key.queue_index = 0xffffffffull;
    key.name = constants.name;                                             // stp x12, x13, [x1, #0x70]
    key.scissor[0] = f32(kFltMaxBits);
    key.scissor[1] = f32(kFltMaxBits);
    key.scissor[2] = f32(kNegFltMaxBits);                                  // stp x12, x14, [x1, #0x80]
    key.scissor[3] = f32(kNegFltMaxBits);
    key.unk_88 = constants.key_vtable + 0x10;
    key.depth_near = 0.0f;                                                 // stur x15, [x1, #0xa4]
    key.depth_far = 1.0f;
    key.viewport[0] = f32(kFltMaxBits);                                    // stp x13, x12, [x1, #0x90]
    key.viewport[1] = f32(kFltMaxBits);
    key.viewport[2] = f32(kNegFltMaxBits);
    key.viewport[3] = f32(kNegFltMaxBits);
    key.unk_b8 = 0;                                                        // strh wzr, [x1, #0xb8]
    key.unk_b9 = 0;
    key.unk_b0 = 0;
    key.job_hint_mode = 0;
    const uint32_t a0 = constants.unk_a0;
    key.unk_a0 = a0;
    key.unk_60 = 0;
    key.unk_68 = 0;
    key.cascade = (int32_t)k;
    key.mask_function = constants.mask_vtable + 0x10;                      // stp x12, xzr, [x1, #0x50]
    key.unk_58 = 0;
    key.unk_30 = -1;                                                       // stp w11, w12, [x1, #0x30]
    key.pass_kind = (int32_t)(k + kCascadePassKindBase);
    // 0x80555b98..0x80555bc4: the scissor from the map size
    int32_t w = f.map_width, h = f.map_height;
    key.scissor[2] = (float)(uint32_t)max0(w);                             // ucvtf; stp s0, s2, [x1, #0x80]
    key.scissor[3] = (float)(uint32_t)max0(h);
    key.scissor[0] = (float)min0(w);                                       // scvtf; stp s1, s3, [x1, #0x78]
    key.scissor[1] = (float)min0(h);
    // 0x80555bc8..0x80555c00: the viewport, the size re-read
    w = f.map_width;
    h = f.map_height;
    key.unk_a0 = a0;
    key.depth_near = 0.0f;
    key.depth_far = 1.0f;
    key.viewport[2] = (float)(uint32_t)max0(w);
    key.viewport[3] = (float)(uint32_t)max0(h);
    key.viewport[0] = (float)min0(w);
    key.viewport[1] = (float)min0(h);
    // 0x80555c04..0x80555c24
    const uint8_t b488 = f.unk_488;
    key.unk_b0 = 0;
    key.unk_b9 = 0;
    key.job_hint_mode = 1;                                                 // str w8 (1), [x1, #0xbc]
    key.unk_10 = 8;
    key.unk_b8 = b488 != 0 ? kUnkB8Set : kUnkB8Clear;
}

/// The cascade case of render_pass_desc_init. The queue is the view's queue set's (clamped) queue 4; the key is
/// built over the defaults (which pass_key_depth_shadow_cascade overwrites, except +0xac and +0xba, never written:
/// the engine's stack bytes, zero here, U whether anything reads them). Registration needs records for the item
/// mask and the pipeline's kRegister; then the key goes into the view's pass entry, which turns on. Job entries
/// follow with the pipeline's job lists on and the item mask inside the queue's required mask: the records are cut
/// into n = min(records / records_per_job, max_jobs) chunks, the last one taking the remainder.
void render_pass_desc_init_cascade(Pipeline& pipeline, const ShadowModule& a, ViewElement& view, int32_t index,
                                   const PassKeyConstants& constants) {
    // 0x80554440..0x80554564: the queue
    const uint32_t q = pass_queue_index(index, view.unk_54dc);
    const int64_t s = view.queue_set;                                      // ldrsb x9
    const int32_t set = pipeline.queue_set_count > (uint32_t)s ? (int32_t)s : 0;   // cmp w11, w9; csel hi
    PassQueue& queue = pipeline.queue_sets[set].queues[q];                 // smaddl; + q << 8 + 0x1d8
    CascadePassKey key;
    std::memset(&key, 0, sizeof key);                                      // (the defaults: all overwritten below)
    // 0x80554590..0x805545b0
    pass_key_depth_shadow_cascade(a, key, view, (uint32_t)(index - 1), 0, constants);
    // 0x805550ac..0x805550e8, 0x805552e4: the registration test
    const uint32_t registered = queue.registered_mask;
    const uint32_t mask = key.item_mask;
    key.registered_mask = registered;                                      // str w8, [sp, #0x54]
    bool present = (queue.present_mask & mask) != 0;
    if (queue.record_count <= 0) present = false;                          // b.le
    if (!present) return;
    const int64_t i = index;                                               // sxtw
    if (!(pipeline.pass_enable[i] & Pipeline::kRegister)) return;
    if (key.pass_flags & KeyPassFlag::kRegisterQueue) queue.registered_mask = registered | mask;   // 0x80555278
    // 0x805550ec..0x80555114: the pass entry
    PassEntry& entry = view.passes[i];
    std::memcpy(&entry.key, &key, sizeof key);
    entry.flags = entry.flags | PassEntry::kOn;
    // 0x80555118..0x80555178: the job entries' gates
    if (!(pipeline.unk_3b15 >> Pipeline::kJobsOnBit3b15 & 1)) return;
    if (!(pipeline.pass_enable[i] & Pipeline::kJobs)) return;
    if (pipeline.job_list == 0) return;
    if (!(pipeline.unk_3b19 >> Pipeline::kJobsOnBit3b19 & 1)) return;
    if ((entry.key.item_mask & ~queue.required_mask) != 0) return;         // bics
    uint32_t n = udiv_a64((uint32_t)queue.record_count, pipeline.records_per_job);
    n = (int32_t)n < pipeline.max_jobs ? n : (uint32_t)pipeline.max_jobs; // csel lt
    if (n == 0) return;
    // 0x8055517c..0x805551c0
    int32_t count = queue.record_count;                                    // w18
    const int32_t total = queue.record_count;                              // w13
    const int32_t last = (int32_t)n - 1;
    if ((int64_t)(int32_t)n - 1 < 0) return;                               // subs; b.lt
    const int32_t chunk = sdiv_a64(total, (int32_t)n);
    const int32_t remainder = (int32_t)((uint32_t)total - (uint32_t)chunk * n);   // msub
    count = sdiv_a64(count, (int32_t)n);
    const float tenth = f32(kTenthBits);
    // 0x805551c4..0x80555258, 0x80555308: the entries
    int32_t start = 0;
    for (int32_t j = 0; j < (int32_t)n; j++) {
        uint32_t e = pipeline.entry_counter;                               // ldadd (atomic in the engine)
        pipeline.entry_counter = e + 1;
        const int32_t extra = last == j ? remainder : 0;
        if (e >= pipeline.entry_limit) e = 0;                              // b.hs -> 0x80555308
        count = (int32_t)((uint32_t)extra + (uint32_t)count);
        JobEntry& job = pipeline.entries[(int32_t)e];                      // smaddl
        const float scaled = (float)count * tenth;                         // scvtf; fmul
        const int32_t half = (int32_t)((uint32_t)count + ((uint32_t)count >> 31)) >> 1;
        const uint32_t times10 = ((uint32_t)count + ((uint32_t)count << 2)) << 1;
        job.view = &view;
        job.queue = &queue;
        job.key = &entry.key;
        job.start = start;
        job.count = count;
        const uint32_t mode = entry.key.job_hint_mode;                     // ldr w1, [x8, #0xbc]
        const uint32_t t = fcvtzu_w(scaled);
        uint32_t hint = mode == JobHintMode::kTimes10 ? times10 : (uint32_t)count;
        hint = mode == JobHintMode::kHalf ? (uint32_t)half : hint;
        hint = mode == JobHintMode::kTenth ? t : hint;
        job.hint = hint;
        const uint32_t p = pipeline.pointer_counter;                       // ldadd
        pipeline.pointer_counter = p + 1;
        if ((int32_t)p < pipeline.pointer_limit) pipeline.pointers[(int32_t)p] = &job;   // b.ge; sxtw
        start = (int32_t)((uint32_t)count + (uint32_t)start);
    }
}

}  // namespace hr::port::shadow
