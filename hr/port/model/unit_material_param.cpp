// A material float parameter set on a model unit; the overview is in model/unit_material_param.h.
#include "port/model/unit_material_param.h"

#include <cstring>

namespace hr::port::model {

// 0x80513400..0x80513494
void model_unit_material_param_set(ModelUnit& mu, float value, int32_t material, int32_t param) {
    // 0x80513400..0x8051341c: every copy (~(-1 << count)) marked as having dirty materials
    const uint32_t h = mu.ring;                                                  // ldrh w8, [x0, #0x14]
    const uint32_t copies = ~(0xffffffffu << ((h >> block::RingState::kCountShift) & 3));   // ubfx; lsl w8, w10(-1), w8; mvn
    mu.ring = (uint16_t)((h & ~kDirtyCopiesMask) | copies << kDirtyCopiesShift); // and; orr lsl #7; strh
    Material* mat = mu.material_pointers ? mu.material_pointers[material]        // ldr x8, [x8, w1, sxtw #3]  0x80513490
                                         : mu.materials + material;              // add x8, x8, sxtw(w1) lsl #7 0x80513430
    const block::MaterialShading* m = mat->shading;                              // ldr x10, [x8]
    const block::ParamRecord* recs = (*m->table)->records;                       // 0x80513438..0x80513448
    // 0x8051344c..0x80513474: a parameter in the block marks its bit in the shared mask
    if (m->block_offsets[param] >= 0) {                                          // ldr w10, [x10, w2, sxtw #2]; tbnz #31
        mat->dirty.shared[param >> 5] |= 1u << (param & 31);                     // asr w12, w2, #5; lsl w10, w10, w2
        mat->dirty.flags |= block::DirtyFlag::kSharedPending;
    }
    std::memcpy(mat->values + recs[param].value_offset, &value, 4);              // smaddl; ldrh +0x10; str s0  0x80513488
}

}  // namespace hr::port::model
