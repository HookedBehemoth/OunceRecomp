// Verified against 0x809ccbc0..0x809cccd4 by line on 2026-11-27: 0 deviations fixed
#include "port/shadow/shadow_module_init.h"

#include "port/shadow/depth_shadow_set_init.h"

namespace hr::port::shadow {

void shadow_module_init_views(ShadowModuleSetup& module, uint32_t view_count, const void* arg2, const void* arg3,
                              void* heap) {
    // -- 0x809ccbe4..0x809ccc10
    module.unk_210 = arg2;
    module.unk_238 = arg3;
    shadow_module_5f8_init(module, heap);
    if (module.config->create_depth_shadow != 1) return;                    // b.ne 0x809cccd8

    // -- 0x809ccc14..0x809ccc58: the depth shadow set and its parameter name
    depth_shadow_set_init(module.set, view_count, module.config->depth, &module, heap);
    shadow_module_register_param(module, "depth_shadow_parameter_0");

    // -- 0x809ccc5c..0x809cccb8: per view, the mask bit and the sun shadow's bounding calc type
    if (int32_t(view_count) >= 1) {
        for (uint64_t v = 0; v != uint64_t(view_count); ++v) {
            module.view_mask |= 1u << (v & 31);                  // lsl w (shift mod 32)
            const uint64_t i = v < uint64_t(uint32_t(module.set.shadow_count)) ? v : 0;   // ldr w (unsigned)
            module.set.shadows[i].bounding_calc_type =
                module.config->check_only != 0 ? BoundingCalcType::kPlanesOnly : BoundingCalcType::kType1;
        }
    }

    // -- 0x809cccbc..0x809cccd4: the extra clip planes
    const uint32_t planes = module.config->ex_clip_plane_num;
    if (planes != 0) shadow_module_ex_clip_planes_init(module, planes, heap);
}

}  // namespace hr::port::shadow
