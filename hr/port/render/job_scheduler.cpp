// The c3 m3 / m15 writers of job_scheduler 0x8007fe60; the overview is in render/job_scheduler.h. Block names (B<n>)
// are job_scheduler's blocks as `tools/re/re --game games/oot fn job_scheduler` prints them.
#include "port/render/job_scheduler.h"

namespace hr::port::render {

namespace {

/// The c3 members B693 writes: m3 the clock phases, m15 the frame word pair
constexpr int kClockMember = 3;
constexpr int kFrameMember = 15;

}  // namespace

// B693 0x80082c60..0x80082d28
void view_block_clocks_write(const SchedulerScene& s, const ViewElement& e, const SchedulerGlobals& g) {
    const SceneClocks& c = *s.clocks;
    // 0x80082c60..0x80082ca4: the four phases (fdiv t / P), the view and its current copy's address
    const float m3_0 = c.clocks[0].time / c.clocks[0].period;   // s8  = [+0x3bdc] / [+0x3bd8]
    SceneView* view = e.view;                                  // x21 = [x22+0x18]
    ViewBlock& b = view->block;                                   // x0 = x21 + 0x3e0
    const uint64_t cpu = b.current_cpu;                                   // [sp+0x28] = [x21+0x3f8]
    const float m3_1 = c.clocks[1].time / c.clocks[1].period;   // s9  = [+0x3be4] / [+0x3be0]
    const float m3_2 = c.clocks[2].time / c.clocks[2].period;   // s10 = [+0x3bec] / [+0x3be8]
    const float m3_3 = c.clocks[3].time / c.clocks[3].period;   // s11 = [+0x3bf4] / [+0x3bf0]
    // 0x80082ca8, 0x80082cb8: the alignment slot twice (results dropped)
    view::block_alignment(b.alignment_vfunc, &b);
    view::block_alignment(b.alignment_vfunc, &b);
    // 0x80082cbc..0x80082cd8: member 3's offset (table entry 3, +0x28), stp s8, s9 / stp s10, s11
    const uint64_t a3 = cpu + b.layout->entries[kClockMember].offset;
    const float m3[4] = {m3_0, m3_1, m3_2, m3_3};
    guest_store(a3, &m3[0], 8);
    guest_store(a3 + 8, &m3[2], 8);
    // 0x80082cdc..0x80082d24: m15 = the 64-bit zero extension of w[[g_84e9fc78]+0xc], at the re-read [x21+0x3f8]
    const uint64_t frame = g.frame_counter;
    const uint64_t cpu2 = b.current_cpu;                                  // [sp+0x20]
    view::block_alignment(b.alignment_vfunc, &b);                        // 0x80082d00
    view::block_alignment(b.alignment_vfunc, &b);                        // 0x80082d10
    const uint64_t a15 = cpu2 + b.layout->entries[kFrameMember].offset;                 // entry 15, +0xb8
    guest_store(a15, &frame, 8);                              // str x9, [x10, x8]
}

// B308..B321 0x80081140..0x80081210

namespace {

// ldadd w(1), w21, [counter + 4]: the old value, the word incremented with wrap-around
int32_t claim(ClaimCounter& c) {
    const int32_t old = c.next;
    c.next = (int32_t)((uint32_t)old + 1u);
    return old;
}

}  // namespace

void view_element_loop(SchedulerScene& s, const SchedulerGlobals& g) {
    // B308: ldrsw x8, [x28+0x130]
    const int32_t n_elements = s.element_count;
    if (n_elements == 0) return;   // cbz -> B321
    // B309..B320: x22 over the elements (stride 0x5548) up to x11 = x22 + n * 0x5548
    for (int32_t i = 0; i < n_elements; ++i) {
        ViewElement* e = s.elements[i];
        // B310: h[x22+0x54dc] bit 0
        if (!(e->flags & ViewElementFlag::kRunsLoop)) continue;
        // B311: the claim counter of index b[x22+8] (0 when b8 >= w[+0x3c40], csel hi), first claim
        const uint32_t idx = s.counter_count > (uint32_t)e->counter_index ? (uint32_t)e->counter_index : 0u;
        ClaimCounter& ctr = s.counters[idx];
        int32_t w21 = claim(ctr);          // ldadd w8, w21, [x9]
        int32_t n = s.work_item_count;                // ldr w8, [x28+0x170]
        if (w21 >= (int32_t)((uint32_t)n + 2u)) continue;   // add w9, w8, #2 (wraps); cmp w21, w9; b.ge B320
        for (;;) {
            // B313
            if (w21 < n) {
                // B314: item w21's vfunc +0x38 unless it is g_84cb5e40
                WorkItem* item = s.work_items[w21];
                const uint64_t fn = item->run_vfunc;
                if (fn != g.skipped_vfunc) run_work_item(fn, item, e);   // B315
            } else if (w21 == n) {
                view_block_clocks_write(s, *e, g);    // B318 -> B319 -> B693
            } else {
                element_tail_work(s, e, w21);    // B318 -> B686
            }
            // B316: claim the next index, yield, re-read the count
            w21 = claim(ctr);                 // ldadd w8, w21, [x9] (0x800811d4)
            os_yield_thread();
            n = s.work_item_count;
            if (w21 >= (int32_t)((uint32_t)n + 2u)) break;   // b.ge B320
        }
    }
}

}  // namespace hr::port::render
