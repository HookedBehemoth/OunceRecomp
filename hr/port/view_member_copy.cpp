// Verified against 0x80355380 .. 0x80355640 by line on 2026-11-27: 0 deviations fixed
// ubo_block_member_copy 0x80355380 (header: hr/port/view_member_copy.h). Block names are the function's blocks as
// `tools/re/re --game games/oot fn ubo_block_member_copy` prints them.
#include "port/view_member_copy.h"

namespace hr::port {

namespace {

// The alignment pair (mask, alignment) the code takes for a block: B0..B1 / B13..B18 (src), B7..B8 / B15..B20 (dst).
// The slot is compared with ubo_alignment_get (x19 = 0x8002a580); otherwise it is called twice: the first result less
// one is the mask, the slot is re-read and, unless it is now the default, called again for the alignment.
void alignment_of(const ViewBlock& b, uint32_t& mask, uint32_t& align) {
    if (b.vf28 == kViewAlignmentDefault) {
        align = 0x100;
        mask = 0xff;
        return;
    }
    mask = hook_view_block_alignment(b.vf28, &b) - 1u;
    if (b.vf28 == kViewAlignmentDefault) align = 0x100;   // (the slot re-read: 0x80355528 / 0x803555a0)
    else align = hook_view_block_alignment(b.vf28, &b);
}

}  // namespace

void view_member_copy(const ViewBlock& src, const ViewBlock& dst, const ViewMemberCopyArgs& a) {
    // B0: the source's copy fields and alignment
    const uint8_t src_b4a = src.b4a;     // w10
    const uint16_t src_h48 = src.h48;    // w9
    const uint32_t src_w40 = src.w40;    // w11
    uint32_t src_mask, src_align;        // w13, w0
    alignment_of(src, src_mask, src_align);
    // B2..B4
    const uint64_t src_base = view_block_cpu_base(src);   // x14
    // B5: the source's entries a2 and a3 (smaddl: signed indices)
    const ViewMemberEntry* entries = src.q10->q0;
    const ViewMemberEntry& first = *(entries + (int64_t)a.src_first);   // x16
    const ViewMemberEntry& last = *(entries + (int64_t)a.src_last);     // x18
    uint32_t dst_copy = a.dst_copy == 0xffffffffu ? a.src_copy : a.dst_copy;   // csel w3, w6, w15, eq
    if (dst_copy == 0xffffffffu) dst_copy = (uint32_t)(dst.b4a >> 4);           // B6
    // B7
    const uint64_t src_q20 = src.q20;     // x2
    const uint32_t first_off = first.w4;  // w15
    const uint16_t last_h8 = last.h8;     // w17
    const uint16_t dst_h48 = dst.h48;     // w20
    const uint32_t dst_w40 = dst.w40;     // w21
    const uint32_t last_w0 = last.w0;     // w18
    const uint32_t last_off = last.w4;    // w16
    uint32_t dst_mask, dst_align;         // w22, w8
    alignment_of(dst, dst_mask, dst_align);
    // B9..B11
    const uint64_t dst_q20 = dst.q20;     // x19
    const uint64_t dst_base = view_block_cpu_base(dst);   // x5
    // B12
    const int32_t dst_sub0 = a.dst_sub == -1 ? a.src_sub : a.dst_sub;   // csel w12, w7, w12, eq
    const uint32_t dst_aligned = (dst_mask + dst_w40) & (0u - dst_align);
    const uint32_t src_cur = (uint32_t)src_b4a >> 4;
    const uint32_t dst_slot = dst_copy * dst_h48 + (uint32_t)dst_sub0;          // madd w12, w3, w20, w12
    const uint32_t src_copy = a.src_copy == 0xffffffffu ? src_cur : a.src_copy; // csel w10, w10, w6, eq
    const uint32_t src_slot = src_copy * src_h48 + (uint32_t)a.src_sub;         // madd w9, w10, w9, w7
    const uint32_t words = (uint32_t)last_h8 * last_w0;                         // mul w10, w17, w18
    uint64_t d = (uint64_t)dst_aligned * (uint64_t)(int64_t)(int32_t)dst_slot + dst_q20;   // madd x8, x8, x12, x19
    const uint32_t bytes = words << 2;                                          // lsl w10, w10, #2
    const uint32_t src_aligned = (src_mask + src_w40) & (0u - src_align);       // and w11, w11, w12
    d = d + dst_base;                                                           // add x8, x8, x5
    uint64_t s = (uint64_t)src_aligned * (uint64_t)(int64_t)(int32_t)src_slot + src_q20;  // madd x9, x11, x9, x2
    const uint64_t span = (uint64_t)last_off - (uint64_t)first_off;             // sub x11, x16, x15
    const uint64_t total = span + (uint64_t)bytes;                              // add x10, x11, x10
    s = s + src_base;                                                           // add x9, x9, x14
    const int64_t size = (int64_t)(int32_t)(uint32_t)total;                     // sxtw x2, w10
    if (src_base == 0) s = 0;                                                   // csel x9, xzr, x9, eq
    if (dst_base == 0) d = 0;                                                   // csel x8, xzr, x8, eq
    const uint64_t from = s + first_off;                                        // add x1, x9, x15
    const ViewMemberEntry* dst_entries = dst.q10->q0;
    const uint64_t to = d + (dst_entries + (int64_t)a.dst_first)->w4;           // smaddl, ldr w11, add x0
    hook_view_memcpy(to, from, size);                                           // b libc_memcpy
}

}  // namespace hr::port
