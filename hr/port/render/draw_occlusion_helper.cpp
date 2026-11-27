// draw_occlusion_helper 0x80078fc0 (record_loop_helper.h): its own engine function, the 0x80 record loop's callee
#include "port/render/record_loop_helper.h"

namespace hr::port::render {

void draw_occlusion_helper(const ShapeItem& item, DrawContext& ctx, uint32_t lod, uint32_t draw_flags) {
    // 0x80078fc0..0x80079004: the LOD limit
    if (!(lod < (uint32_t)(item.lod_limit_bits >> ShapeItem::kLodLimitShift & ShapeItem::kLodLimitMask))) return;
    // 0x80079004..0x8007901c, 0x80079830..0x8007986c: the geometry mode
    const uint8_t mode = item.shape->geometry_mode;
    if (mode != ctx.geometry_mode) {
        ctx.geometry_mode = mode;
        command_set_geometry_mode(ctx.job->command_buffer, mode);
        if (mode == GeometryMode::kMode1 || (ctx.flags & ContextFlag::kGeometryMode1))
            ctx.flags = (ctx.flags & ~ContextFlag::kGeometryMode1) | (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);
    }
    // 0x80079038..0x8007903c: the material bind
    if (!(draw_material_bind(&ctx, &item, 0) & 1)) return;
    // 0x80079040..0x800790d8: the path (draw_path_choose's operations; gate A's refusal returns with nothing added)
    int32_t triangles = 0;
    if (draw_path_choose(ctx, item, lod, draw_flags, &triangles)) ctx.triangle_count = ctx.triangle_count + triangles;
}

}  // namespace hr::port::render
