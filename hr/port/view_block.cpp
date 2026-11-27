// Verified against 0x80081140 .. 0x80081210, 0x80082be4 .. 0x80082d28, 0x806dc9c4 .. 0x806dcac4, 0x80354af4 .. 0x80354b20, 0x80354f08 .. 0x80354f40 by line on 2026-11-27: 1 deviation fixed, 2 listed (see hr/port/view_block.h)
// The c3 m3 / m15 writers and the m3 copies (header: hr/port/view_block.h). Block names (B<n>) are job_scheduler's
// blocks as `tools/re/re --game games/oot fn job_scheduler` prints them.
#include "port/view_block.h"

#include "port/view_member_copy.h"

namespace hr::port {

void view_block_clocks_write(const ViewSchedScene& s, const ViewElement& e, const ViewSchedGlobals& g) {
    const ViewClockScene& c = *s.clocks;
    // 0x80082c60..0x80082ca4: the four phases (fdiv t / P), the view and its current copy's address
    const float m3_0 = c.clocks[0].time / c.clocks[0].period;   // s8  = [+0x3bdc] / [+0x3bd8]
    ViewSceneView* view = e.q18;                                  // x21 = [x22+0x18]
    ViewBlock& b = view->block;                                   // x0 = x21 + 0x3e0
    const uint64_t cpu = b.q18;                                   // [sp+0x28] = [x21+0x3f8]
    const float m3_1 = c.clocks[1].time / c.clocks[1].period;   // s9  = [+0x3be4] / [+0x3be0]
    const float m3_2 = c.clocks[2].time / c.clocks[2].period;   // s10 = [+0x3bec] / [+0x3be8]
    const float m3_3 = c.clocks[3].time / c.clocks[3].period;   // s11 = [+0x3bf4] / [+0x3bf0]
    // 0x80082ca8, 0x80082cb8: the alignment slot twice (results dropped)
    hook_view_block_alignment(b.vf28, &b);
    hook_view_block_alignment(b.vf28, &b);
    // 0x80082cbc..0x80082cd8: member 3's offset (table entry 3, +0x28), stp s8, s9 / stp s10, s11
    const uint64_t a3 = cpu + b.q10->q0[3].w4;
    const float m3[4] = {m3_0, m3_1, m3_2, m3_3};
    hook_view_store(a3, &m3[0], 8);
    hook_view_store(a3 + 8, &m3[2], 8);
    // 0x80082cdc..0x80082d24: m15 = the 64-bit zero extension of w[[g_84e9fc78]+0xc], at the re-read [x21+0x3f8]
    const uint64_t frame = g.frame_84e9fc78_c;
    const uint64_t cpu2 = b.q18;                                  // [sp+0x20]
    hook_view_block_alignment(b.vf28, &b);                        // 0x80082d00
    hook_view_block_alignment(b.vf28, &b);                        // 0x80082d10
    const uint64_t a15 = cpu2 + b.q10->q0[15].w4;                 // entry 15, +0xb8
    hook_view_store(a15, &frame, 8);                              // str x9, [x10, x8]
}

namespace {

// ldadd w(1), w21, [counter + 4]: the old value, the word incremented with wrap-around
int32_t claim(ViewClaimCounter& c) {
    const int32_t old = c.w4;
    c.w4 = (int32_t)((uint32_t)old + 1u);
    return old;
}

}  // namespace

void view_block_scheduler_pass(ViewSchedScene& s, const ViewSchedGlobals& g) {
    // B308: ldrsw x8, [x28+0x130]
    const int32_t n_elements = s.w130;
    if (n_elements == 0) return;   // cbz -> B321
    // B309..B320: x22 over the elements (stride 0x5548) up to x11 = x22 + n * 0x5548
    for (int32_t i = 0; i < n_elements; ++i) {
        ViewElement* e = s.q138[i];
        // B310: h[x22+0x54dc] bit 0
        if (!(e->h54dc & 1)) continue;
        // B311: the claim counter of index b[x22+8] (0 when b8 >= w[+0x3c40], csel hi), first claim
        const uint32_t idx = s.w3c40 > (uint32_t)e->b8 ? (uint32_t)e->b8 : 0u;
        ViewClaimCounter& ctr = s.q3c48[idx];
        int32_t w21 = claim(ctr);          // ldadd w8, w21, [x9]
        int32_t n = s.w170;                // ldr w8, [x28+0x170]
        if (w21 >= (int32_t)((uint32_t)n + 2u)) continue;   // add w9, w8, #2 (wraps); cmp w21, w9; b.ge B320
        for (;;) {
            // B313
            if (w21 < n) {
                // B314: item w21's vfunc +0x38 unless it is g_84cb5e40
                ViewWorkItem* item = s.q178[w21];
                const uint64_t fn = item->vf38;
                if (fn != g.g_84cb5e40) hook_view_work_item(fn, item, e);   // B315
            } else if (w21 == n) {
                view_block_clocks_write(s, *e, g);    // B318 -> B319 -> B693
            } else {
                hook_view_element_tail(s, e, w21);    // B318 -> B686
            }
            // B316: claim the next index, yield, re-read the count
            w21 = claim(ctr);                 // ldadd w8, w21, [x9] (0x800811d4)
            hook_yield_thread();
            n = s.w170;
            if (w21 >= (int32_t)((uint32_t)n + 2u)) break;   // b.ge B320
        }
    }
}

namespace {

// The alignment pair of a block as ubo_view_camera_write takes it (0x806dc9e0..0x806dc9f4 with 0x806dd860..
// 0x806ddb80 for view 0; 0x806dca2c..0x806dca40 with 0x806dd898..0x806ddba8 for this view): x11 = [g_84cb56e0]
// = ubo_alignment_get
void camera_alignment_of(const ViewBlock& b, uint32_t& mask, uint32_t& align) {
    if (b.vf28 == kViewAlignmentDefault) {
        align = 0x100;
        mask = 0xff;
        return;
    }
    mask = hook_view_block_alignment(b.vf28, &b) - 1u;
    if (b.vf28 == kViewAlignmentDefault) align = 0x100;
    else align = hook_view_block_alignment(b.vf28, &b);
}

}  // namespace

void view_camera_m3_copy(const ViewArray& v, int64_t index) {
    // 0x806dc9c4: cbz x23 (the view index) -> 0x806dced0
    if (index == 0) return;
    const ViewSceneView& v0 = v.q18[0];          // x26 = [x27+0x18]
    const ViewSceneView& vi = v.q18[index];      // x28
    const ViewBlock& sb = v0.block;
    const ViewBlock& db = vi.block;
    // view 0: b42a, h428, w420, its alignment, q400, the CPU base
    const uint8_t s_b = sb.b4a;                  // w14
    const uint16_t s_h = sb.h48;                 // w13
    const uint32_t s_w = sb.w40;                 // w15
    uint32_t s_mask, s_align;                    // w16, w0
    camera_alignment_of(sb, s_mask, s_align);
    const uint64_t s_q = sb.q20;                 // x17
    const uint64_t s_base = view_block_cpu_base(sb);   // x25 (0x806dd4b8: 0)
    // 0x806dca10..0x806dca28: view 0's member 3 entry (+0x24 count, +0x28 offset, +0x2c words)
    const ViewMemberEntry& e3 = sb.q10->q0[3];
    const uint8_t d_b = db.b4a;                  // w24
    const uint16_t d_h = db.h48;                 // w19
    const uint32_t d_w = db.w40;                 // w21
    const uint16_t e_h8 = e3.h8;                 // w27
    const uint32_t e_w0 = e3.w0;                 // w22
    const uint32_t e_off = e3.w4;                // w18
    uint32_t d_mask, d_align;                    // w20, w8
    camera_alignment_of(db, d_mask, d_align);
    const uint64_t d_q = db.q20;                 // x10
    const uint64_t d_base = view_block_cpu_base(db);   // x9
    // 0x806dca5c..0x806dcac0
    const uint32_t d_aligned = (d_mask + d_w) & (0u - d_align);
    const uint64_t d_cs = (uint64_t)(uint32_t)(d_b >> 4) * d_h;                 // umull x11, w11, w19
    uint64_t d = (uint64_t)(uint32_t)d_cs * d_aligned + d_q;                    // umaddl x8, w11, w8, x10
    const uint32_t s_aligned = (s_mask + s_w) & (0u - s_align);
    const uint64_t s_cs = (uint64_t)(uint32_t)(s_b >> 4) * s_h;                 // umull x11, w11, w13
    d = d + d_base;                                                             // add x8, x8, x9
    uint64_t s = (uint64_t)(uint32_t)s_cs * s_aligned + s_q;                    // umaddl x10, w11, w10, x17
    const uint32_t words = (uint32_t)e_h8 * e_w0;                               // mul w11, w27, w22
    s = s + s_base;                                                             // add x10, x10, x25
    const uint32_t bytes = words << 2;
    if (s_base == 0) s = 0;                                                     // csel x10, xzr, x10, eq
    const int64_t size = (int64_t)(int32_t)bytes;                               // sxtw x2, w11
    if (d_base == 0) d = 0;                                                     // csel x8, xzr, x8, eq
    const uint64_t from = s + e_off;                                            // add x1, x10, x18
    const uint64_t to = d + db.q10->q0[3].w4;                                   // this view's entry 3 (+0x28)
    hook_view_memcpy(to, from, size);                                           // bl f_83c62370 (memcpy)
}

void view_pool_m3_copy(const ViewArray& v, uint32_t a1) {
    // 0x80354af4..0x80354b20: the view, a1 clamped to 0 when a1 >= count (unsigned)
    const uint32_t u1 = a1 < (uint32_t)v.w10 ? a1 : 0u;
    // 0x80354f0c: cbz w20 (a1 unclamped)
    if (a1 == 0) return;
    ViewMemberCopyArgs a;
    a.src_first = 3;
    a.src_last = 3;
    a.dst_first = 3;
    a.dst_last = 3;
    a.src_copy = 0xffffffffu;
    a.src_sub = 0;
    a.dst_copy = 0xffffffffu;
    a.dst_sub = -1;
    view_member_copy(v.q18[0].block, v.q18[u1].block, a);   // x0 = [x19+0x18] + 0x3e0, x1 = x25 + 0x3e0
}

}  // namespace hr::port
