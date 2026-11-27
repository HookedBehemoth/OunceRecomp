// Verified against 0x835c3140..0x835c31d4 by line on 2026-11-27: 0 deviations fixed
//
// context_geometry_mode_set 0x835c3140 (render/geometry_mode_set.h). No float operation. Exactness: the mode byte is
// stored before the call, the flags word is re-read after it (0x835c31a4).
#include "port/render/geometry_mode_set.h"

namespace hr::port::render {

/// The mode compared with the last one; on a change: stored, set on the command buffer
/// (nvnCommandBufferSetGeometryProcessingMode through [[g_84cae798]]), and the kGeometryMode1 flag rewritten when the
/// mode is kMode1 or the flag is set (cmp; ccmp; b.eq), to (mode == kMode1).
bool context_geometry_mode_set(DrawContext& ctx, const ShapeResource& shape) {
    // 0x835c3154..0x835c3160
    const uint8_t mode = shape.geometry_mode;                             // ldrb [x1+0x69e]
    const uint8_t last = ctx.geometry_mode;                               // ldrb [x0+0x3b]
    if (mode != last) {
        // 0x835c317c..0x835c31d0
        const JobHolder* job = ctx.job;                                   // ldr x8, [x0, #0x28] (before the store)
        ctx.geometry_mode = mode;                                         // strb w19, [x0, #0x3b]
        command_set_geometry_mode(job->command_buffer, mode);             // blr (cmd, mode)
        const uint32_t flags = ctx.flags;                                 // re-read after the call
        if (mode == GeometryMode::kMode1 || (flags & ContextFlag::kGeometryMode1) != 0)
            ctx.flags = (flags & ~ContextFlag::kGeometryMode1) |
                        (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);   // csel eq; orr
    }
    return mode != last;                                                  // cset ne
}

}  // namespace hr::port::render
