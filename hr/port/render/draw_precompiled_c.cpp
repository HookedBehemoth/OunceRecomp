// Verified against 0x80296540..0x80296c30 by line on 2026-11-27 (with 0x80523890 by line for the inlined draw):
//   0 deviations fixed; the same behaviour as draw_instance_loop<0x10c>.
//
// draw_precompiled_c 0x80296540 (render/draw_precompiled_c.h): the loop of drawer index 0x10c, C.
#include "port/render/draw_precompiled_c.h"

namespace hr::port::render {

int32_t draw_precompiled_c(const InstanceDrawSet& set, InstanceDrawContext& ctx, const ShapeItem& item, int32_t lod,
                           uint32_t mask) {
    return draw_instance_loop<DrawerIndex::kContextBit8 | DrawerIndex::kPrecompiledList | DrawerIndex::kMaskSel80>(
        set, ctx, item, lod, mask);
}

}  // namespace hr::port::render
