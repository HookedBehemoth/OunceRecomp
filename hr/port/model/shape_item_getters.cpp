// Verified (see shape_item_getters.h) by line on 2026-11-27: model_shape_item_count 0x80517330,
// model_shape_item_get 0x80517340, model_shape_item_get_b 0x835ba2e0 (whole)
#include "port/model/shape_item_getters.h"

namespace hr::port::model {

int32_t model_shape_item_count_default(const ModelUnitSetup& unit) {
    return unit.shape_count;                                                      // ldrh w0, [x0, #0xf4]
}

ShapeItemObject* model_shape_item_get_default(const ModelUnitSetup& unit, int32_t k) {
    return unit.items[int64_t(k)];                                                // ldr x0, [x8, w1, sxtw #3]
}

ShapeItemObject* model_shape_item_get_b_default(const ModelUnitSetup& unit, int32_t k) {
    return unit.items[int64_t(k)];                                                // ldr x0, [x8, w1, sxtw #3]
}

}  // namespace hr::port::model
