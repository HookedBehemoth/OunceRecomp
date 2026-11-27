// Verified against 0x80b96390 .. 0x80b9651c by line on 2026-11-27: 0 deviations fixed (on the literal form,
// hr/port/lds_casters_add.cpp; this file is its readability pass, object code identical:
// work/handover/tools/port_neutral.py)
// model_lds_casters_add_b (header: port/model/lds_casters_b.h).
#include "port/model/lds_casters_b.h"

namespace hr::port::model {

uint32_t model_lds_casters_add_b(LocalDepthShadow& sb, const ShadowModel& model, uint32_t bit) {
    if (sb.mode_c != LocalDepthShadow::kModeOn) return 0;                  // 0x80b963b4..0x80b963c0
    if (sb.mode_d & LocalDepthShadow::kModeOn) return 0;                   // 0x80b963c4..0x80b963c8
    return model_lds_casters_add(sb, model, bit);
}

}  // namespace hr::port::model
