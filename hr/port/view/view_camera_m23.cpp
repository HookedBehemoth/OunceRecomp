// The c3 m23 member of ubo_view_camera_write 0x806dc520; the overview is in view/view_camera_m23.h. Verified by line
// and by tests/occluder_build.
#include "port/view/view_camera_m23.h"

namespace hr::port::view {

// 0x806dd35c..0x806dd474
void view_camera_m23_write(const ViewBlock& b, uint64_t occluder, uint64_t depth_grid) {
    const uint64_t cur = b.current_cpu;   // x19 = [VR+0x3f8], loaded before the calls
    if (occluder != 0 && depth_grid != 0) {
        // 0x806dd42c: the slot called twice without the compare
        block_alignment(b.alignment_vfunc, &b);
        block_alignment(b.alignment_vfunc, &b);
        guest_memcpy(cur + b.layout->entries[kDepthGridMember].offset, depth_grid, kDepthGridBytes);
        return;
    }
    // 0x806dd364 / 0x806ddae4
    if (b.alignment_vfunc != kAlignmentGetAddress) {
        block_alignment(b.alignment_vfunc, &b);
        if (b.alignment_vfunc != kAlignmentGetAddress) block_alignment(b.alignment_vfunc, &b);
    }
    // 0x806dd37c: stp x10, x9 = (1, 1), (1.0f, 1.0f); memset(+0x10, 0, 0x2410)
    const uint64_t at = cur + b.layout->entries[kDepthGridMember].offset;
    const uint64_t header[2] = {0x0000000100000001ull, 0x3f8000003f800000ull};
    guest_store(at, header, 16);
    guest_memset(at + 0x10, 0, kDepthGridBytes - 0x10);
}

}  // namespace hr::port::view
