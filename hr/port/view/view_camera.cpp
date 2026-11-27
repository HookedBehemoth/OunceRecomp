// The c3 m3 copy of ubo_view_camera_write 0x806dc520; the overview is in view/view_camera.h.
#include "port/view/view_camera.h"

namespace hr::port::view {

namespace {

// The alignment pair of a block as ubo_view_camera_write takes it (0x806dc9e0..0x806dc9f4 with 0x806dd860..
// 0x806ddb80 for view 0; 0x806dca2c..0x806dca40 with 0x806dd898..0x806ddba8 for this view): x11 = [g_84cb56e0]
// = ubo_alignment_get
void camera_alignment_of(const ViewBlock& b, uint32_t& mask, uint32_t& align) {
    if (b.alignment_vfunc == kAlignmentGetAddress) {
        align = kDefaultAlignment;
        mask = kDefaultAlignment - 1;
        return;
    }
    mask = block_alignment(b.alignment_vfunc, &b) - 1u;
    if (b.alignment_vfunc == kAlignmentGetAddress) align = kDefaultAlignment;
    else align = block_alignment(b.alignment_vfunc, &b);
}

/// The c3 member the clock phases are (m3)
constexpr int32_t kClockMember = 3;

}  // namespace

// 0x806dc9c4..0x806dcac4
void view_camera_m3_copy(const ViewArray& v, int64_t index) {
    // 0x806dc9c4: cbz x23 (the view index) -> 0x806dced0
    if (index == 0) return;
    const SceneView& v0 = v.views[0];          // x26 = [x27+0x18]
    const SceneView& vi = v.views[index];      // x28
    const ViewBlock& sb = v0.block;
    const ViewBlock& db = vi.block;
    // view 0: its copy state, stride, size, alignment, offset and CPU base
    const uint8_t s_state = sb.copy_state;                  // w14
    const uint16_t s_stride = sb.copy_stride;                 // w13
    const uint32_t s_size = sb.copy_size;                 // w15
    uint32_t s_mask, s_align;                    // w16, w0
    camera_alignment_of(sb, s_mask, s_align);
    const uint64_t s_offset = sb.offset;                 // x17
    const uint64_t s_base = block_cpu_base(sb);   // x25 (0x806dd4b8: 0)
    // 0x806dca10..0x806dca28: view 0's member 3 entry (+0x24 count, +0x28 offset, +0x2c words)
    const MemberEntry& e3 = sb.layout->entries[kClockMember];
    const uint8_t d_state = db.copy_state;                  // w24
    const uint16_t d_stride = db.copy_stride;                 // w19
    const uint32_t d_size = db.copy_size;                 // w21
    const uint16_t e_words = e3.element_words;                 // w27
    const uint32_t e_count = e3.count;                 // w22
    const uint32_t e_off = e3.offset;                // w18
    uint32_t d_mask, d_align;                    // w20, w8
    camera_alignment_of(db, d_mask, d_align);
    const uint64_t d_offset = db.offset;                 // x10
    const uint64_t d_base = block_cpu_base(db);   // x9
    // 0x806dca5c..0x806dcac0
    const uint32_t d_aligned = (d_mask + d_size) & (0u - d_align);
    const uint64_t d_cs = (uint64_t)(uint32_t)(d_state >> kCurrentCopyShift) * d_stride;                 // umull x11, w11, w19
    uint64_t d = (uint64_t)(uint32_t)d_cs * d_aligned + d_offset;                    // umaddl x8, w11, w8, x10
    const uint32_t s_aligned = (s_mask + s_size) & (0u - s_align);
    const uint64_t s_cs = (uint64_t)(uint32_t)(s_state >> kCurrentCopyShift) * s_stride;                 // umull x11, w11, w13
    d = d + d_base;                                                             // add x8, x8, x9
    uint64_t s = (uint64_t)(uint32_t)s_cs * s_aligned + s_offset;                    // umaddl x10, w11, w10, x17
    const uint32_t words = (uint32_t)e_words * e_count;                               // mul w11, w27, w22
    s = s + s_base;                                                             // add x10, x10, x25
    const uint32_t bytes = words << 2;
    if (s_base == 0) s = 0;                                                     // csel x10, xzr, x10, eq
    const int64_t size = (int64_t)(int32_t)bytes;                               // sxtw x2, w11
    if (d_base == 0) d = 0;                                                     // csel x8, xzr, x8, eq
    const uint64_t from = s + e_off;                                            // add x1, x10, x18
    const uint64_t to = d + db.layout->entries[kClockMember].offset;                                   // this view's entry 3 (+0x28)
    guest_memcpy(to, from, size);                                           // bl f_83c62370 (memcpy)
}

}  // namespace hr::port::view
