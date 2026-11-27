// Verified against the spans in shadow/local_shadow_pass.h by line on 2026-11-27: 5 deviations fixed
// The local depth shadows' light loop of pass_local_shadow; the overview and the spans are in
// shadow/local_shadow_pass.h.
// Exactness: the block's matrices keep the code's register program (the cofactor expansion of R's
// inverse, R = V × box with its × 0 terms of the implicit row (0, 0, 0, 1), every fmadd / fmsub / fnmsub as std::fma); the vector
// fmla chains lane by lane; the float gates keep their NaN sides (b.ls, fcsel gt, fcmp ne); crc32x is CRC-32 over
// the key's 14 doublewords; the job sort is the code's cocktail sort (the same shape as pass_job_caller's).
#include "port/shadow/local_shadow_pass.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::shadow {

namespace {

constexpr uint32_t kDepthShadowPassByte = 8;     // the key's +0x04: the depthshadow pass
constexpr uint64_t kKeyPassFlags = 0x400000;     // the key's +0x18
constexpr uint64_t kWholeRange = 0xffffffff00000000ull;
constexpr size_t kKeyMatchBytes = 0x70;
constexpr int kKeyMatchWords = 14;
constexpr int32_t kModeSkipDepth = 2;            // M+0xc08
constexpr int32_t kTypeSkipDepth = 8;            // L+0x7e8
constexpr int32_t kTypeNoJitter = 0xb;
constexpr uint8_t kWindModeOn = 1;               // M+0xbc8
constexpr uint8_t kStateDepthPending = 2;        // L+0x5f0 bit 1
constexpr uint32_t kFltMaxBits = 0x7f7fffffu;
constexpr uint32_t kMinusFltMaxBits = 0xff7fffffu;
constexpr uint32_t kSphereRadiusBits = 0x3e99999au;    // 0.3 (the block's +0x11c)
constexpr uint32_t kRangeExtendDampEndBits = 0x3a83126fu;   // 0.001 (the block's +0x134 with kRangeExtend)
constexpr uint32_t kVariationBytes = 0x170;
constexpr uint32_t kWriteMaskBase = 0xfffffff0u;
constexpr uint32_t kWriteMaskG = 2u, kWriteMaskB = 4u;

float bits(uint32_t u) { return f32_from_bits(u); }

uint32_t crc32x(uint32_t crc, uint64_t data) {
    crc ^= (uint32_t)data;
    for (int i = 0; i < 32; i++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    crc ^= (uint32_t)(data >> 32);
    for (int i = 0; i < 32; i++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    return crc;
}

/// 0x8025674c..0x80256804: the jobs sorted by order, ascending (the cocktail sort of pass_job_caller, inlined)
void jobs_sort(RecordedJob** jobs, int32_t count) {
    int32_t lo = 0;
    int32_t hi = count - 1;
    while (lo < hi) {                                                      // B54: b.ge
        const uint32_t lo_start = (uint32_t)lo;
        RecordedJob* carried = jobs[lo_start];
        int32_t position = lo;
        int32_t last = lo;
        for (uint64_t n = (uint64_t)(uint32_t)hi - lo_start, p = lo_start + 1; n != 0; n--, p++) {
            RecordedJob* next = jobs[p];
            if (carried->order > next->order) {                            // b.gt (signed)
                jobs[p - 1] = next;
                jobs[p] = carried;
                last = position;                                           // mov w10, w15 (before its add)
            } else {
                carried = next;
            }
            position++;
        }
        if (last <= lo) return;                                            // B61: b.le
        lo = last;
        for (int64_t j = (int64_t)(uint32_t)last; j > (int64_t)lo_start; j--) {
            RecordedJob* left = jobs[j - 1];
            RecordedJob* right = jobs[j];
            if (right->order < left->order) {                              // b.ge skips
                jobs[j - 1] = right;
                jobs[j] = left;
                lo = (int32_t)j;
            }
        }
        if (lo == last) return;                                            // B66: b.ne
        hi = last;
    }
}

/// B311..B312, B791..B794: the observer's begin (0) / end (4) event: holder, kind, the key's pass kind; +0x10 and
/// +0x18 zero; +0x20 and +0x28 the view (x22)
void observer_event(ViewElement& view, PassHolder& holder, int32_t kind, int32_t pass_kind,
                    const render::ObserverDefaults& defaults) {
    const render::PassObserver& obs = view.observer;
    if (obs.enabled_function == defaults.no_observer) return;              // cmp x8, x20 (g_84cb5d98)
    if (!(render::call_observer_enabled(obs.enabled_function, &obs) & 1)) return;
    render::PassObserverEvent event;
    event.holder = &holder;
    event.kind = kind;
    event.pass_kind = pass_kind;
    event.pass = &view;
    event.pass_2 = &view;
    render::call_observer_notify(obs.notify_function, &obs, &event);
}

/// A64 lane helpers
void fmla(Vec4& d, const Vec4& n, float s) {
    for (int k = 0; k < 4; k++) d.v[k] = std::fma(n.v[k], s, d.v[k]);
}
Vec4 fmul(const Vec4& n, float s) {
    Vec4 r;
    for (int k = 0; k < 4; k++) r.v[k] = n.v[k] * s;
    return r;
}
Vec4 row4(const float* m) {
    Vec4 r;
    std::memcpy(r.v, m, sizeof r.v);
    return r;
}
void put(LocalShadowBlock& b, int offset, float v) { b.words[offset / 4] = v; }
void put_bits(LocalShadowBlock& b, int offset, uint32_t v) { std::memcpy(&b.words[offset / 4], &v, 4); }
void put_row(LocalShadowBlock& b, int offset, const Vec4& v) { std::memcpy(&b.words[offset / 4], v.v, sizeof v.v); }

}  // namespace

void local_shadow_casters_call(LocalShadowManager& m, LocalShadowLight& light, int32_t light_index,
                               const float* bias, PassHolder& holder, const LocalShadowPassConstants& constants) {
    // ---- 0x80256500..0x8025654c: the pass list entry, the view's bias words, the map target ---------------------
    const int32_t per_list = constants.lights_per_list[m.lights_per_list_index];
    // sdiv: a zero divisor gives 0, INT32_MIN / -1 gives INT32_MIN
    const int32_t list = per_list == 0 ? 0
                         : (per_list == -1 ? (int32_t)(0u - (uint32_t)light_index) : light_index / per_list);
    const uint32_t list_index = (uint32_t)list < m.pass_list_count ? (uint32_t)list : 0u;   // b.hs B688
    const LightPassListEntry& pass_entry = m.pass_list[(int32_t)list_index];   // sxtw
    const int32_t slot = (int32_t)((uint32_t)light_index - (uint32_t)list * (uint32_t)per_list);   // msub
    pass_entry.view_bias[1] = bias[0];                                     // view+0x4d4
    pass_entry.view_bias[0] = bias[1];                                     // view+0x4d0
    pass_local_shadow_depth(light, holder, 1);
    // ---- 0x80256550..0x8025660c: the pass key -------------------------------------------------------------------
    PassQueue* queue = pass_entry.queue;
    PassCallKey key;
    std::memset(&key, 0, sizeof key);                                      // (+0xac, +0xba, +0xdc: not written)
    CascadePassKey& k = key.key;
    k.item_mask = 0xffffffffu;
    k.pass_byte = kDepthShadowPassByte;
    k.view_index = (uint32_t)slot;
    k.unk_0c = (uint32_t)slot;
    k.unk_10 = 0;
    k.unk_14 = 0;
    k.pass_flags = kKeyPassFlags;
    k.queue_index = 0xffffffffu;
    k.unk_28 = 0;
    k.unk_30 = -1;
    k.pass_kind = -1;
    k.cascade = 0;
    for (float& f : k.unk_3c) f = 1.0f;
    k.registered_mask = 0;
    k.mask_function = constants.key_mask_object;
    k.unk_58 = constants.manager_address;
    k.unk_60 = constants.key_bias_function;
    k.unk_68 = 0;
    k.name = constants.key_name;
    const float scissor[4] = {bits(kFltMaxBits), bits(kFltMaxBits), bits(kMinusFltMaxBits), bits(kMinusFltMaxBits)};
    std::memcpy(k.scissor, scissor, sizeof scissor);
    k.unk_88 = constants.key_vtable + 0x10;
    std::memcpy(k.viewport, scissor, sizeof scissor);
    k.unk_a0 = constants.rotation_mode;
    k.depth_near = 0;
    k.depth_far = 1.0f;
    k.unk_b0 = 0;
    k.unk_b8 = 0;
    k.unk_b9 = 0;
    k.job_hint_mode = 0;
    key.queue = queue;
    key.range = kWholeRange;
    key.out = nullptr;
    key.unk_d8 = 0;
    // ---- 0x80256628..0x80256648: the gates ----------------------------------------------------------------------
    ViewElement& view = *pass_entry.view;
    const uint64_t unk_5e8 = view.unk_5e8;
    if (queue->record_count < 1 || queue->present_mask == 0) return;       // cmp; ccmp; b.eq B77
    if (view.flags & ViewElementFlag::kNoJobs) return;                    // ldrh [x22+0xc]; tbnz #0
    // ---- 0x8025664c..0x80256720: the record ---------------------------------------------------------------------
    const QueueKeyRecord* found = nullptr;
    const int32_t records = queue->key_record_count;
    if (records >= 1) {
        uint64_t words[kKeyMatchWords];
        std::memcpy(words, &key, sizeof words);
        uint32_t crc = 0xffffffffu;
        for (int w = 0; w < kKeyMatchWords; w++) crc = crc32x(crc, words[w]);
        const uint64_t limit = queue->key_record_limit;
        for (uint64_t j = 0; j != (uint64_t)(uint32_t)records; j++) {
            const QueueKeyRecord& r = queue->key_records[j < limit ? j : 0];
            if ((r.crc ^ crc) != 0xffffffffu) continue;                    // cmn w8, #1
            if (std::memcmp(r.key, &key, kKeyMatchBytes) != 0) continue;
            found = &r;
            break;
        }
    }
    if (found == nullptr) {                                                // B311..B312, B791..B794
        observer_event(view, holder, render::ObserverEvent::kBegin, k.pass_kind, constants.observer);
        uint64_t range = kWholeRange;                                      // [sp+0xde0]
        pass_draw_inline(queue, &holder, &key, &view, &range, 0, nullptr, unk_5e8);
        observer_event(view, holder, render::ObserverEvent::kEnd, k.pass_kind, constants.observer);
        return;
    }
    // ---- 0x80256724..0x80256898: the record's jobs, sorted, their command lists called ------------------------
    if (found->job_count < 1) return;
    if (found->job_count >= 2) jobs_sort(found->jobs, found->job_count);
    const int32_t n = found->job_count;
    if (n == 0) return;
    RecordedJob* copy[0xff];                                               // sp+0x5e8
    uint64_t handles[0xff];                                                // sp+0xde0
    std::memcpy(copy, found->jobs, (size_t)((int64_t)(n - 1) * 8 + 8));
    int32_t count = 0;
    for (int64_t j = 0; j < (int64_t)n; j++) {
        if (copy[j]->flags & RecordedJob::kRecorded) handles[count++] = copy[j]->command_handle;
    }
    if (count > 0) command_call_commands(holder.command_buffer, count, handles);
}

bool local_shadow_resolve_state(const LocalShadowLight& light, ResolveBlendState& state) {
    const float alpha = light.shadow_alpha;
    const int32_t ao = light.ao_type;
    if (ao == 0 && (alpha <= 0.0f)) return false;                          // cbnz; fcmp; b.ls (NaN draws)
    uint8_t* s = state.bytes;
    auto h = [s](int o, uint16_t v) { std::memcpy(s + o, &v, 2); };
    auto w = [s](int o, uint32_t v) { std::memcpy(s + o, &v, 4); };
    auto x = [s](int o, uint64_t v) { std::memcpy(s + o, &v, 8); };
    const uint64_t b2e = 0x0505010106060505ull, b36 = 0x0606050501010606ull, b3e = 0x0101060605050101ull;
    h(0x02, 0);
    x(0x58, 0);
    w(0x60, 0);
    x(0x08, 0x3f8000003f800000ull);
    x(0x10, 0x3f8000003f800000ull);
    x(0x20, 0xffffffff00000000ull);
    s[0x6d] = 0;
    x(0x36, b36);
    x(0x3e, b3e);
    x(0x4e, b36);
    s[0x6e] = 0;
    w(0x18, 0);
    x(0x2e, b2e);
    x(0x46, b2e);
    h(0x56, 0x101);
    s[0x66] = 5;
    w(0x67, 0x01010101u);
    h(0x6b, 0x202);
    w(0x70, 0xffffffffu);
    w(0x04, 0xff);
    const uint32_t b_bit = ao == 0 ? 0u : kWriteMaskB;                     // csel eq
    const uint32_t g_bits = alpha > 0.0f ? (kWriteMaskBase | kWriteMaskG) : kWriteMaskBase;   // csel gt
    w(ResolveBlendState::kWriteMask, b_bit | g_bits);
    w(0x28, 0x02020202u);
    h(0x2c, 0x404);
    h(0x00, 1);
    h(0x64, 0x107);
    return true;
}

const void* local_shadow_resolve_program(const LocalShadowManager& m, const LocalShadowLight& light) {
    const ResolveProgramSet& set = *m.programs;
    const uint32_t options = set.option_count;
    auto stride = [&](uint32_t k) -> uint32_t { return set.options[k < options ? k : 0u].stride; };
    const uint32_t jitter = (m.flags & LocalManagerFlag::kJitter) ? (uint32_t)(light.type != kTypeNoJitter) : 0u;
    uint32_t v = (uint32_t)light.pcf_type * stride(0);                     // mul
    v = (light.glass != 0.0f ? stride(1) : 0u) + v;                        // fcmp; b.ne (NaN: taken)
    v = jitter * stride(2) + v;                                            // madd
    v = (light.shadow_alpha > 0.0f ? stride(3) : 0u) + v;                  // csel gt
    v = (uint32_t)light.ao_type * stride(4) + v;
    const uint32_t fade = (light.flags & LocalLightFlag::kPixelDistFadeout) ? stride(5) : 0u;   // and asr #31
    // adds; b.le: Z or N != V, the sign of the sum without wrapping
    const bool le = (int64_t)(int32_t)fade + (int64_t)(int32_t)v <= 0;
    v = fade + v;
    if (le) return set.program_0;                                          // B702
    const uint32_t index = v - 1;
    const uint32_t clamped = index < set.variation_count ? index : 0u;     // b.hs: x24 stays the base
    return set.variations + (uint64_t)clamped * kVariationBytes;           // umaddl
}

void local_shadow_block_fill(LocalShadowBlock& block, const LocalShadowLight& light, const LocalShadowMainCamera& cam,
                             const float (*proj)[4], float tan_half_fovy, const ResolveTargetSize& size) {
    // ---- 0x80257474..0x802574e4: the box in the main camera's view: R = view × [box; (0, 0, 0, 1)] ------------
    const Vec4 box0 = row4(light.box_matrix[0]), box1 = row4(light.box_matrix[1]), box2 = row4(light.box_matrix[2]);
    const Vec4 w_row{{0, 0, 0, 1.0f}};                                     // g_83e40770
    Vec4 r[3];
    for (int i = 0; i < 3; i++) {
        const float* vr = cam.view[i];
        Vec4 acc = fmul(box0, vr[0]);
        fmla(acc, box1, vr[1]);
        fmla(acc, box2, vr[2]);
        fmla(acc, w_row, vr[3]);
        r[i] = acc;
    }
    const Vec4& a = r[0];                                                  // v1 / v12 (sp+0x70)
    const Vec4& b = r[1];                                                  // v13 (sp+0x60)
    const Vec4& c = r[2];                                                  // v0 (sp+0x160)
    // ---- 0x80257508..0x802575cc: the determinant (the × z terms are the row (0, 0, 0, 1)'s, z = d9 = 0) -------
    const float z = 0.0f;
    float s27 = c.v[3], s30 = c.v[0] * b.v[3], s24 = c.v[2], s20 = b.v[0] * c.v[3], s25 = b.v[0] * c.v[1];
    float s23 = c.v[1], s21 = c.v[0] * b.v[2], s14 = c.v[0] * b.v[1], s15 = b.v[0] * c.v[2];
    float s28 = s30 * z, s7 = s20 * z, s31 = s27 * b.v[1], s29 = s24 * b.v[3], s22 = s27 * b.v[2];
    float s19 = s23 * b.v[3], s18 = s24 * b.v[1];
    float s8 = s25 + s28, s17 = s21 + s7;
    s7 = s14 + s7;
    float s26 = s31 * z, s16 = s29 * z, s3 = s22 * z, s4 = s19 * z;
    float s12 = s26 + s8;
    s8 = s23 * b.v[2];
    s17 = s16 + s17;
    float s6 = s3 + s18;
    s6 = s6 + s4;
    s4 = s4 + s7;
    s17 = s17 * a.v[1];
    s7 = s15 + s14;
    s16 = s16 + s8;
    s7 = s7 + s8;
    s16 = s16 + s26;
    s26 = s15 + s28;
    s16 = s16 * a.v[0];
    s3 = s3 + s26;
    s26 = s21 + s25;
    s26 = s26 + s18;
    s16 = std::fma(s4, a.v[2], s16);
    s7 = s7 - s26;
    s26 = z * a.v[3];
    s16 = std::fma(s3, a.v[1], s16);
    s3 = std::fma(s6, a.v[0], s17);
    s3 = std::fma(s12, a.v[2], s3);
    s3 = std::fma(s26, s7, s3);
    s16 = s3 - s16;
    Vec4 inv0{{s3, 0, 0, 0}}, inv1{{s4, 0, 0, 0}}, inv2{{s6, 0, 0, 0}}, inv3{{s7, 0, 0, 0}};   // B171 directly
    if (s16 != 0.0f) {                                                     // b.eq B171 (NaN: goes on)
        // ---- 0x802575d0..0x80257788: the cofactors (register program) ---------------------------------------
        const float s0c = c.v[0];
        s27 = s27 * z;
        float s1 = 0.0f;                                                   // movi d1
        const float s2 = a.v[0];                                           // v2 = a
        const float s3a = a.v[1], s6a = a.v[2], s17a = a.v[3];
        const float s5 = b.v[0], s13 = b.v[3], s26b = b.v[1], s28b = b.v[2];
        s12 = s23 * z;
        s18 = s8 - s18;
        s20 = s30 - s20;
        s22 = s29 - s22;
        s19 = s31 - s19;
        s21 = s15 - s21;
        s25 = s14 - s25;
        s7 = s24 - s27;
        s24 = s24 * z;
        float s9 = s0c * s1;
        s4 = s23 - s27;
        float s10 = s0c - s27;
        float s11 = s28b * s1;
        s8 = s5 * s1;
        s23 = s24 - s12;
        s27 = s12 - s9;
        s12 = s26b * s1;
        s24 = s24 - s9;
        s9 = s13 * s1;
        s14 = s24 * s13;
        s15 = s24 * s17a;
        float s0 = s12 - s11;
        s11 = s11 - s8;
        s30 = s8 - s12;
        s12 = s18 * s17a;
        s29 = s9 - s26b;
        s31 = s5 - s9;
        s8 = s0 * s17a;
        s14 = std::fma(s10, s28b, s14);
        s15 = std::fma(s10, s6a, s15);
        s1 = std::fma(s29, s6a, s8);
        const float spill_80 = std::fma(s19, s6a, s12);                    // str s8, [sp, #0x80]
        s8 = s27 * s13;
        s12 = s27 * s17a;
        s8 = std::fma(s10, s26b, s8);
        s10 = std::fma(s10, s3a, s12);
        s12 = s11 * s17a;
        s12 = std::fma(s31, s6a, s12);
        s31 = s31 * s3a;
        s29 = std::fma(s29, s2, s31);
        s31 = s21 * s17a;
        s21 = s21 * s3a;
        s31 = std::fma(s20, s6a, s31);
        s20 = s20 * s3a;
        s18 = std::fma(s18, s2, s21);
        s18 = std::fma(s25, s6a, s18);
        s19 = std::fma(s19, s2, s20);
        s20 = s28b - s9;
        s9 = s23 * s13;
        const float s13b = b.v[0];                                         // mov v13.16b, v5.16b: s13 = b.x from here
        s19 = std::fma(s25, s17a, -s19);                                   // fnmsub
        s9 = std::fma(s4, s28b, s9);
        float s28 = s27 * s28b;
        s25 = std::fma(s4, s13b, -s8);                                     // fnmsub
        s9 = std::fma(s7, s26b, -s9);                                      // fnmsub
        s28 = std::fma(s23, s13b, s28);
        const float s26n = std::fma(-s26b, s24, s28);                      // fmsub
        s28 = s11 * s3a;
        s0 = std::fma(s0, s2, s28);
        s28 = std::fma(s30, s17a, -s29);                                   // fnmsub
        float s17 = s23 * s17a;
        s0 = std::fma(s30, s6a, s0);
        s17 = std::fma(s4, s6a, s17);
        float s6 = s27 * s6a;
        s6 = std::fma(s23, s2, s6);
        s21 = std::fma(s24, s3a, -s6);                                     // fnmsub
        s6 = std::fma(-s3a, s7, s17);                                      // fmsub
        s17 = std::fma(s20, s3a, s1);
        s1 = spill_80;
        s20 = std::fma(-s2, s20, s12);                                     // fmsub
        s24 = std::fma(-s13b, s7, s14);                                    // fmsub (s13 = b.x)
        s7 = std::fma(s7, s2, -s15);                                       // fnmsub
        s27 = std::fma(-s2, s4, s10);                                      // fmsub s27, s12 (= a.x), s4, s10
        s23 = std::fma(s22, s3a, s1);
        s22 = std::fma(-s2, s22, s31);                                     // fmsub s22, s12 (= a.x), s22, s31
        const float inv = 1.0f / s16;
        inv0 = Vec4{{inv * s9, inv * s6, inv * s17, inv * s23}};
        inv1 = Vec4{{inv * s24, inv * s7, inv * s20, inv * s22}};
        inv2 = Vec4{{inv * s25, inv * s27, inv * s28, inv * s19}};
        inv3 = Vec4{{inv * s26n, inv * s21, -(s0 * inv), -(s18 * inv)}};
    }
    // ---- 0x802577f8..0x802578a8: the clip matrix P × R ----------------------------------------------------------
    Vec4 clip[4];
    for (int i = 0; i < 4; i++) {
        const float* p = proj[i];
        Vec4 acc = fmul(a, p[0]);
        fmla(acc, b, p[1]);
        fmla(acc, c, p[2]);
        fmla(acc, w_row, p[3]);
        clip[i] = acc;
    }
    // ---- 0x802577dc..0x802577f0, B536: the height damp words --------------------------------------------------
    float damp_start = light.height_damp_start;
    float damp_end = light.height_damp_end;
    if (light.flags & LocalLightFlag::kRangeExtend) {
        damp_start = 0.0f;
        damp_end = bits(kRangeExtendDampEndBits);
    }
    // ---- 0x80257830..0x80257978: the camera words and D in view space ------------------------------------------
    const float tan_aspect = tan_half_fovy * cam.aspect;
    const float neg_zero = -0.0f;                                          // movi v0.2s, #0x80, lsl #24
    const float dx = light.direction[0], dy = light.direction[1], dz = light.direction[2];
    const float* v0 = cam.view[0];
    const float* v1 = cam.view[1];
    const float* v2 = cam.view[2];
    const float d_x = std::fma(v0[2], dz, std::fma(v0[1], dy, v0[0] * dx));
    const float d_y = std::fma(v1[2], dz, std::fma(v1[1], dy, v1[0] * dx));
    const float d_z = std::fma(v2[2], dz, std::fma(v2[1], dy, v2[0] * dx));
    // ---- 0x80257934..0x8025798c: 1 / the target size -----------------------------------------------------------
    const uint32_t width = size.width > 1 ? size.width : 1u;               // csinc hi
    const uint32_t height_clamped = size.height > 1 ? size.height : 1u;
    const uint32_t height = size.kind == 3 ? size.height : height_clamped; // b.eq B179 keeps the raw height
    const float inv_width = 1.0f / (float)width;                           // ucvtf; fdiv
    const float inv_height = 1.0f / (float)height;
    // ---- 0x802579cc..0x80257a6c: the stores ---------------------------------------------------------------------
    std::memcpy(&block.words[0x00 / 4], cam.inv_view, sizeof cam.inv_view);
    put(block, 0x30, cam.near_z);
    put(block, 0x34, cam.far_z - cam.near_z);
    put(block, 0x38, tan_aspect);
    put(block, 0x3c, -tan_half_fovy);
    put(block, 0x40, tan_aspect * z);
    put(block, 0x44, tan_half_fovy * neg_zero);
    for (int i = 0; i < 4; i++) put_row(block, 0x50 + 0x10 * i, clip[i]);
    put_row(block, 0x90, inv0);
    put_row(block, 0xa0, inv1);
    put_row(block, 0xb0, inv2);
    put_row(block, 0xc0, inv3);
    std::memcpy(&block.words[0xd0 / 4], light.shadow_matrix, sizeof light.shadow_matrix);
    put(block, 0x110, light.sphere_position[0]);
    put(block, 0x114, light.sphere_position[1]);
    put(block, 0x118, light.sphere_position[2]);
    put_bits(block, 0x11c, kSphereRadiusBits);
    put_bits(block, 0x120, light.shadow_pcf_offset);
    put_bits(block, 0x124, light.shadow_pcf_offset);
    put_bits(block, 0x128, light.ao_pcf_offset);
    put_bits(block, 0x12c, light.ao_pcf_offset);
    put(block, 0x130, damp_start);
    put(block, 0x134, damp_end);
    put(block, 0x138, light.shadow_alpha);
    put(block, 0x13c, light.glass);
    put(block, 0x140, light.box_min[1]);                                   // w[L+0x66c]
    put(block, 0x144, light.box_max[1]);                                   // w[L+0x678]
    put_bits(block, 0x148, light.ao_upper_damp[0]);
    put_bits(block, 0x14c, light.ao_upper_damp[1]);
    put(block, 0x150, light.fade_out_start);
    put(block, 0x154, light.fade_out_end);
    put(block, 0x158, light.ao_scale);
    put(block, 0x160, d_x);
    put(block, 0x164, d_y);
    put(block, 0x168, d_z);
    put(block, 0x170, inv_width);
    put(block, 0x174, inv_height);
}

void local_shadow_light(LocalShadowManager& m, const LightListEntry& entry, PassHolder& holder,
                        const LocalShadowMainCamera& cam, const LocalShadowPassConstants& constants) {
    LocalShadowLight& light = *entry.light;
    if (!(light.flags & LocalLightFlag::kDrawDepth)) return;               // tbz #2, B35
    light.draw_marks[light.draw_mark_count - 1] = 0;                       // sturb wzr, [x9, #-1]
    const bool skip_depth = m.mode == kModeSkipDepth && light.type == kTypeSkipDepth &&
                            (light.flags & LocalLightFlag::kDepthSkip21) && !(light.state & kStateDepthPending);
    if (!skip_depth) {                                                     // B684..B687 → B84
        // 0x802564e0..0x802564fc, B597, B730: the casters' bias pair
        // the own pair (bit 8, B597) branches back to the wind test: the wind pair overrides it (B730: csel eq)
        const float* bias = m.default_bias;                                // [sp+0x48] = M+0xb4c
        if (light.flags & LocalLightFlag::kOwnBias) bias = light.own_bias;
        if (m.wind_mode == kWindModeOn && (m.wind_on & 1) && (light.flags & LocalLightFlag::kWindBias)) {
            bias = m.wind_bias;
        }
        local_shadow_casters_call(m, light, entry.light_index, bias, holder, constants);
        local_shadow_target_pop(light, holder);                            // B77..B80
        light.state &= (uint8_t)~kStateDepthPending;                       // B81
        if (light.handle_slot != nullptr) local_shadow_publish_texture_handle(light);
    }
    // B84
    light.draw_marks[light.draw_mark_count - 1] = 0;
    if (m.flags & LocalManagerFlag::kResolve) {
        ResolveTargetSize size;
        local_shadow_resolve_target_begin(holder, size);
        ResolveBlendState state;
        if (local_shadow_resolve_state(light, state)) {
            draw_state_blend(state, holder, light.ao_scale);
            const void* program = local_shadow_resolve_program(m, light);
            local_shadow_bind_program(program, holder);
            local_shadow_bind_textures(program, light, holder);
            const float tan_half_fovy = math_tanf(cam.fovy * 0.5f);        // fmul s0, s0, 0.5
            const float (*proj)[4] = main_projection_matrix();
            LocalShadowBlock* block = local_shadow_block_alloc();
            if (block != nullptr) local_shadow_block_fill(*block, light, cam, proj, tan_half_fovy, size);
            local_shadow_resolve_draw(program, block, holder);
        }
        local_shadow_resolve_target_end(holder);                           // B283
    }
    light.flags |= LocalLightFlag::kDrawn;                                 // B34: ldset 8
}

}  // namespace hr::port::shadow
