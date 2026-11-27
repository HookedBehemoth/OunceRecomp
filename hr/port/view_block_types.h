// Verified against 0x80082c60 .. 0x80082d28, 0x806dc9c4 .. 0x806dcac4, 0x80354b18 .. 0x80354b2c, 0x80355380 .. 0x803554f8 by line on 2026-11-27: 0 deviations fixed
//   (the layout: B+0x10 table, 12-byte entries +0 w / +4 w / +8 h; B+0x18, +0x20, +0x38 -> +0x10 -> +0x100, +0x40 w,
//   +0x48 h, +0x4a b nibbles; view stride 0x480 (smaddl at 0x80354b20); b[view+0x46a] bit 0 at 0x80354b28)
// The c3 view block (`gsys_context`) as the engine code addresses it: an agl::UniformBlock at view+0x3e0 of each
// model-scene view (0x480 bytes, the array [V+0x18], count w[V+0x10] of ubo_view_camera_write's a0), with its member
// table and its ring of copies. Offsets are on the block B (= view + 0x3e0) and, in brackets, on the view.
//
//   B+0x00 vtable: slot +0x28 the alignment (ubo_alignment_get 0x8002a580 returns 0x100; the callers compare the
//          slot with it, or with [g_84cb56e0] = 0x8002a580, and use 0x100 / 0xff without calling)       C
//   B+0x10 [view+0x3f0] q -> +0 q: the member table, 12 bytes a member: +0 w count, +4 w byte offset in a copy,
//          +8 h the member's size in words per element (I: the memcpy sizes are h8 * w0 * 4)          C (layout)
//   B+0x18 [view+0x3f8] q: the CPU address of the current copy (ubo_model_scene_view_write sets it)       C
//   B+0x20 [view+0x400] q: the block's byte offset in its memory                                         C
//   B+0x38 [view+0x418] q -> +0x10 q -> +0x100 q: the memory's CPU base (0 when either link is 0)       C
//   B+0x40 [view+0x420] w: the copy size before alignment                                                C
//   B+0x48 [view+0x428] h: the copy index stride (copies of one sub-slot are h48 apart)                  C
//   B+0x4a [view+0x42a] b: low nibble the copy count, high nibble the current copy                       C
//
// The address of copy c, sub-slot s, member m: base + align(w40) * (s + c * h48) + q20 + member offset, base being
// the CPU base above (0 gives 0, the offset still added). Each caller inlines it with its own integer widths
// (view_block.cpp, view_member_copy.cpp).
#pragma once

#include <cstdint>

namespace hr::port {

/// A member table entry (12 bytes)
struct ViewMemberEntry {
    uint32_t w0 = 0;   // +0 the element count
    uint32_t w4 = 0;   // +4 the byte offset in a copy
    uint16_t h8 = 0;   // +8 words per element
    uint16_t h_a = 0;  // +0xa (not read)
};

/// [B+0x10]: +0 the entries
struct ViewMemberLayout {
    const ViewMemberEntry* q0 = nullptr;
};

/// [B+0x38]: +0x10 -> +0x100 the CPU base
struct ViewMemoryInner {
    uint64_t q100 = 0;   // +0x100 the CPU base address (an address in the process that runs the port)
};
struct ViewMemory {
    const ViewMemoryInner* q10 = nullptr;   // +0x10
};

/// The c3 block B (view + 0x3e0)
struct ViewBlock {
    uint64_t vf28 = 0x8002a580u;              // [B+0]+0x28 the alignment slot (the guest function's address)
    const ViewMemberLayout* q10 = nullptr;    // +0x10 [view+0x3f0]
    uint64_t q18 = 0;                         // +0x18 [view+0x3f8] the current copy's CPU address
    uint64_t q20 = 0;                         // +0x20 [view+0x400]
    const ViewMemory* q38 = nullptr;          // +0x38 [view+0x418]
    uint32_t w40 = 0;                         // +0x40 [view+0x420]
    uint16_t h48 = 0;                         // +0x48 [view+0x428]
    uint8_t b4a = 0;                          // +0x4a [view+0x42a]
};

/// A model-scene view (0x480 bytes): the fields the c3 writers read
struct ViewSceneView {
    ViewBlock block;    // +0x3e0
    uint8_t b46a = 0;   // +0x46a bit 0: the view is written (ubo_view_camera_write 0x806dc5b4, ubo_view_pool_write)
};

/// ubo_alignment_get 0x8002a580
constexpr uint64_t kViewAlignmentDefault = 0x8002a580u;

/// HOOK (virtual): [B+0]+0x28 called as fn(B), the block's alignment in bytes (w0). Called only when the slot is not
/// ubo_alignment_get, except in job_scheduler's m3 / m15 writes, which call it unconditionally and drop the result.
uint32_t hook_view_block_alignment(uint64_t fn, const ViewBlock* b);

/// The CPU base [[B+0x38]+0x10]+0x100, or 0 (the loads at 0x803553d0..0x803553e0, 0x806dc9fc..0x806dca0c)
inline uint64_t view_block_cpu_base(const ViewBlock& b) {
    if (!b.q38) return 0;
    const ViewMemoryInner* m = b.q38->q10;
    if (!m) return 0;
    return m->q100;
}

}  // namespace hr::port
