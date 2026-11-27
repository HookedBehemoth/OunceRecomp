// The c3 member copies between views, 0x80354ac0..0x80355640 in address order; the overview is in view/view_pool.h.
// Block names are ubo_block_member_copy's blocks as `tools/re/re --game games/oot fn ubo_block_member_copy` prints
// them.
#include "port/view/view_pool.h"

namespace hr::port::view {

namespace {

/// The c3 member the clock phases are (m3)
constexpr int32_t kClockMember = 3;

// The alignment pair (mask, alignment) the code takes for a block: B0..B1 / B13..B18 (src), B7..B8 / B15..B20 (dst).
// The slot is compared with ubo_alignment_get (x19 = 0x8002a580); otherwise it is called twice: the first result less
// one is the mask, the slot is re-read and, unless it is now the default, called again for the alignment.
void alignment_of(const ViewBlock& b, uint32_t& mask, uint32_t& align) {
    if (b.alignment_vfunc == kAlignmentGetAddress) {
        align = kDefaultAlignment;
        mask = kDefaultAlignment - 1;
        return;
    }
    mask = block_alignment(b.alignment_vfunc, &b) - 1u;
    if (b.alignment_vfunc == kAlignmentGetAddress) align = kDefaultAlignment;   // (the slot re-read: 0x80355528 / 0x803555a0)
    else align = block_alignment(b.alignment_vfunc, &b);
}

}  // namespace

// ubo_view_pool_write 0x80354ac0: 0x80354af4..0x80354b20 and 0x80354f0c..0x80354f40
void view_pool_m3_copy(const ViewArray& v, uint32_t a1) {
    // 0x80354af4..0x80354b20: the view, a1 clamped to 0 when a1 >= count (unsigned)
    const uint32_t u1 = a1 < (uint32_t)v.count ? a1 : 0u;
    // 0x80354f0c: cbz w20 (a1 unclamped)
    if (a1 == 0) return;
    MemberCopyArgs a;
    a.src_first = kClockMember;
    a.src_last = kClockMember;
    a.dst_first = kClockMember;
    a.dst_last = kClockMember;
    a.src_copy = kCurrentCopy;
    a.src_sub = 0;
    a.dst_copy = kCurrentCopy;
    a.dst_sub = kSourceSubSlot;
    ubo_block_member_copy(v.views[0].block, v.views[u1].block, a);   // x0 = [x19+0x18] + 0x3e0, x1 = x25 + 0x3e0
}

// 0x80355380..0x80355640
void ubo_block_member_copy(const ViewBlock& src, const ViewBlock& dst, const MemberCopyArgs& a) {
    // B0..B4: the source's copy fields, alignment and CPU base
    const uint8_t src_state = src.copy_state;     // w10
    const uint16_t src_stride = src.copy_stride;  // w9
    const uint32_t src_size = src.copy_size;      // w11
    uint32_t src_mask, src_align;                 // w13, w0
    alignment_of(src, src_mask, src_align);
    const uint64_t src_base = block_cpu_base(src);   // x14
    // B5: the source's entries a2 and a3 (smaddl: signed indices); the destination copy
    const MemberEntry* entries = src.layout->entries;
    const MemberEntry& first = *(entries + (int64_t)a.src_first);   // x16
    const MemberEntry& last = *(entries + (int64_t)a.src_last);     // x18
    uint32_t dst_copy = a.dst_copy == kCurrentCopy ? a.src_copy : a.dst_copy;   // csel w3, w6, w15, eq
    if (dst_copy == kCurrentCopy) dst_copy = (uint32_t)(dst.copy_state >> kCurrentCopyShift);   // B6
    // B7..B11: the destination's copy fields, alignment and CPU base
    const uint64_t src_offset = src.offset;           // x2
    const uint32_t first_off = first.offset;          // w15
    const uint16_t last_words = last.element_words;   // w17
    const uint16_t dst_stride = dst.copy_stride;      // w20
    const uint32_t dst_size = dst.copy_size;          // w21
    const uint32_t last_count = last.count;           // w18
    const uint32_t last_off = last.offset;            // w16
    uint32_t dst_mask, dst_align;                     // w22, w8
    alignment_of(dst, dst_mask, dst_align);
    const uint64_t dst_offset = dst.offset;           // x19
    const uint64_t dst_base = block_cpu_base(dst);    // x5
    // B12: the two addresses and the size, in the code's order and widths
    const int32_t dst_sub0 = a.dst_sub == kSourceSubSlot ? a.src_sub : a.dst_sub;   // csel w12, w7, w12, eq
    const uint32_t dst_aligned = (dst_mask + dst_size) & (0u - dst_align);
    const uint32_t src_cur = (uint32_t)src_state >> kCurrentCopyShift;
    const uint32_t dst_slot = dst_copy * dst_stride + (uint32_t)dst_sub0;         // madd w12, w3, w20, w12
    const uint32_t src_copy = a.src_copy == kCurrentCopy ? src_cur : a.src_copy;  // csel w10, w10, w6, eq
    const uint32_t src_slot = src_copy * src_stride + (uint32_t)a.src_sub;        // madd w9, w10, w9, w7
    const uint32_t words = (uint32_t)last_words * last_count;                     // mul w10, w17, w18
    uint64_t d = (uint64_t)dst_aligned * (uint64_t)(int64_t)(int32_t)dst_slot + dst_offset;   // madd x8, x8, x12, x19
    const uint32_t bytes = words << 2;                                            // lsl w10, w10, #2
    const uint32_t src_aligned = (src_mask + src_size) & (0u - src_align);        // and w11, w11, w12
    d = d + dst_base;                                                             // add x8, x8, x5
    uint64_t s = (uint64_t)src_aligned * (uint64_t)(int64_t)(int32_t)src_slot + src_offset;  // madd x9, x11, x9, x2
    const uint64_t span = (uint64_t)last_off - (uint64_t)first_off;               // sub x11, x16, x15
    const uint64_t total = span + (uint64_t)bytes;                                // add x10, x11, x10
    s = s + src_base;                                                             // add x9, x9, x14
    const int64_t size = (int64_t)(int32_t)(uint32_t)total;                       // sxtw x2, w10
    if (src_base == 0) s = 0;                                                     // csel x9, xzr, x9, eq
    if (dst_base == 0) d = 0;                                                     // csel x8, xzr, x8, eq
    const uint64_t from = s + first_off;                                          // add x1, x9, x15
    const MemberEntry* dst_entries = dst.layout->entries;
    const uint64_t to = d + (dst_entries + (int64_t)a.dst_first)->offset;         // smaddl, ldr w11, add x0
    guest_memcpy(to, from, size);                                                 // b libc_memcpy
}

}  // namespace hr::port::view
