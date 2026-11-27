// Verified against 0x800715e0..0x80072960 by line on 2026-11-27 (the loop, the inline geometry mode and LOD list draw;
//   the inlined ubo_object_bind against 0x80296c30 by its decompiled structure and its address computation by line):
//   0 deviations fixed; the same behaviour as draw_instance_loop<8>.
//
// draw_bind_object_ubo 0x800715e0 (render/draw_bind_object_ubo.h): the loop of drawer index 0x008, C.
#include "port/render/draw_bind_object_ubo.h"

namespace hr::port::render {

int32_t draw_bind_object_ubo(const InstanceDrawSet& set, InstanceDrawContext& ctx, const ShapeItem& item, int32_t lod,
                             uint32_t mask) {
    return draw_instance_loop<DrawerIndex::kPrecompiledList>(set, ctx, item, lod, mask);
}

}  // namespace hr::port::render
