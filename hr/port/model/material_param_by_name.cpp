// A named material parameter set on a model unit; the overview is in model/material_param_by_name.h.
#include "port/model/material_param_by_name.h"

#include "port/model/unit_material_param.h"

namespace hr::port::model {

// 0x809856a0..0x80985740
void model_unit_material_param_set_by_name(ModelUnit& mu, float value, uint64_t name) {
    const int32_t n = unit_material_count(mu);                             // blr [vt+0xc8]         0x809856cc
    if (n < 1) return;                                                     // cmp w0, #1; b.lt
    for (int32_t i = 0; i != n; i++) {                                     // 0x809856e0..0x8098572c
        const int32_t p = unit_material_param_index(mu, i, name);          // blr [vt+0xe0]         0x809856fc
        if (p == kNoParam) continue;                                       // cmn w0, #1; b.eq
        if (mu.param_set_vfunc == kMaterialParamSetAddress) model_unit_material_param_set(mu, value, i, p);   // blr [vt+0x128] 0x80985720
        else call_unit_material_param_set(mu.param_set_vfunc, value, mu, i, p);
    }
}

}  // namespace hr::port::model
