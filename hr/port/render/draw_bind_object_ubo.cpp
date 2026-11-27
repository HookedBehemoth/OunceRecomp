// UNVERIFIED: not yet verified line by line
//
// draw_bind_object_ubo 0x800715e0 (render/draw_bind_object_ubo.h): the loop of drawer index 0x008, I.
#include "port/render/draw_bind_object_ubo.h"

namespace hr::port::render {

int32_t draw_bind_object_ubo(const InstanceDrawSet& set, InstanceDrawContext& ctx, const ShapeItem& item, int32_t lod,
                             uint32_t mask) {
    return draw_instance_loop<DrawerIndex::kPrecompiledList>(set, ctx, item, lod, mask);
}

}  // namespace hr::port::render
