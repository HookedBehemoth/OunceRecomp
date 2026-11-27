// The c3 view block (`gsys_context`) as the engine code addresses it: an agl::UniformBlock at view+0x3e0 of each
// model-scene view (0x480 bytes, the array [V+0x18], count w[V+0x10] of ubo_view_camera_write's a0), with its member
// table and its ring of copies. Offsets are on the block B (= view + 0x3e0) and, in brackets, on the view.
//
// Verified layout against 0x80082c60 .. 0x80082d28, 0x806dc9c4 .. 0x806dcac4, 0x80354b18 .. 0x80354b2c,
// 0x80355380 .. 0x803554f8 by line on 2026-11-27: 0 deviations fixed (the B+0x10 table, 12-byte entries +0 w / +4 w /
// +8 h; B+0x18, +0x20, +0x38 -> +0x10 -> +0x100, +0x40 w, +0x48 h, +0x4a b nibbles; view stride 0x480 (smaddl at
// 0x80354b20); b[view+0x46a] bit 0 at 0x80354b28) (on the literal form, hr/port/view_block_types.h,
// view_member_copy.h; this file is its readability pass, object code identical: work/handover/tools/port_neutral.py)
//
// The address of copy c, sub-slot s, member m: base + align(copy_size) * (s + c * copy_stride) + offset + member
// offset, base being the memory's CPU base (0 gives 0, the offset still added). Each caller inlines it with its own
// integer widths (view/view_pool.cpp, view/view_camera.cpp). Owner of every field: the engine (the view's setup and
// ubo_model_scene_view_write, which flips the current copy and sets its CPU address).
#pragma once

#include <cstdint>

namespace hr::port::view {

/// A member table entry (12 bytes)
struct MemberEntry {
    uint32_t count = 0;            // +0: the element count
    uint32_t offset = 0;           // +4: the byte offset in a copy
    uint16_t element_words = 0;    // +8: words per element (I: the memcpy sizes are words * count * 4)
    uint16_t unk_a = 0;            // +0xa: not read
};

/// [B+0x10]: +0 the entries
struct MemberLayout {
    const MemberEntry* entries = nullptr;
};

/// [B+0x38] -> +0x10: +0x100 the CPU base
struct BlockMemoryInner {
    uint64_t cpu_base = 0;   // +0x100: the CPU base address (an address in the process that runs the port)
};
/// [B+0x38]
struct BlockMemory {
    const BlockMemoryInner* inner = nullptr;   // +0x10
};

/// The low / high nibble of ViewBlock::copy_state
constexpr uint32_t kCopyCountMask = 0xf;
constexpr uint32_t kCurrentCopyShift = 4;

/// The c3 block B (view + 0x3e0)
struct ViewBlock {
    uint64_t alignment_vfunc = 0x8002a580u;   // [B+0]+0x28: the alignment slot (the guest function's address)
    const MemberLayout* layout = nullptr;     // +0x10 [view+0x3f0]
    uint64_t current_cpu = 0;                 // +0x18 [view+0x3f8]: the current copy's CPU address
    uint64_t offset = 0;                      // +0x20 [view+0x400]: the block's byte offset in its memory
    const BlockMemory* memory = nullptr;      // +0x38 [view+0x418]
    uint32_t copy_size = 0;                   // +0x40 [view+0x420]: the copy size before alignment
    uint16_t copy_stride = 0;                 // +0x48 [view+0x428]: copies of one sub-slot are copy_stride apart
    uint8_t copy_state = 0;                   // +0x4a [view+0x42a]: low nibble the copy count, high the current copy
};

/// A model-scene view (0x480 bytes): the fields the c3 writers read
struct SceneView {
    ViewBlock block;    // +0x3e0
    uint8_t flags = 0;  // +0x46a: see SceneViewFlag
};

namespace SceneViewFlag {
constexpr uint8_t kWritten = 1u << 0;   // the view is written (ubo_view_camera_write 0x806dc5b4, ubo_view_pool_write)
}  // namespace SceneViewFlag

/// The view array of ubo_view_camera_write / ubo_view_pool_write (their a0)
struct ViewArray {
    int32_t count = 0;               // +0x10
    SceneView* views = nullptr;      // +0x18: 0x480 bytes apart in the game; consecutive here
};

/// ubo_alignment_get 0x8002a580, the default alignment slot (returns kDefaultAlignment)
constexpr uint64_t kAlignmentGetAddress = 0x8002a580u;
constexpr uint32_t kDefaultAlignment = 0x100;

/// The integration (virtual): [B+0]+0x28 called as fn(B), the block's alignment in bytes (w0). Called only when the
/// slot is not ubo_alignment_get, except in job_scheduler's m3 / m15 writes, which call it unconditionally and drop
/// the result.
uint32_t block_alignment(uint64_t fn, const ViewBlock* b);

/// The integration: libc_memcpy of size bytes from the source address to the destination address (guest addresses)
void guest_memcpy(uint64_t dst, uint64_t src, int64_t size);

/// The CPU base [[B+0x38]+0x10]+0x100, or 0 (the loads at 0x803553d0..0x803553e0, 0x806dc9fc..0x806dca0c)
inline uint64_t block_cpu_base(const ViewBlock& b) {
    if (!b.memory) return 0;
    const BlockMemoryInner* m = b.memory->inner;
    if (!m) return 0;
    return m->cpu_base;
}

}  // namespace hr::port::view
