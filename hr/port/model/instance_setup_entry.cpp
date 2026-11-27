// Verified (see instance_setup_entry.h) by line on 2026-11-27: model_instance_setup 0x805134c0..0x80513980 and
// f_80519aa0 0x80519aa0 (whole)
#include "port/model/instance_setup_entry.h"

#include "port/model/variant_flag.h"

namespace hr::port::model {

namespace {

/// The flag of state bit n changed: the set and the material are marked (0x80519bb8..0x80519bd8)
void mark_material(PassMaterialSet& s, int64_t m) {
    s.flags |= kMaterialSetRebuild;                                               // ldrb [x8+0x21]; orr #1
    s.materials[m].flags |= MaterialFlag::kRebuild;                               // [x8+8] re-read; orr #2
}

}  // namespace

int32_t material_option_value(const ShadingParamCache& o, uint32_t n) {
    switch (n) {                                                                  // table g_83f782a1
    case 0: return (o.flags_160 >> 2) & 1;
    case 1: return (o.flags_160 >> 3) & 1;
    case 2: return (o.flags_160 >> 4) & 1;
    case 3: return (o.flags_160 >> 5) & 1;
    case 4: return o.flags_161 & 1;
    case 7: return o.flags_15d == 2;
    case 8: return (o.flags_208 >> 2) & 1;
    case 10: return (o.flags_208 >> 5) & 1;
    case 12: return (o.flags_208 >> 6) & 1;
    case 13: return (o.flags_208 >> 3) & 1;
    case 15: return (o.flags_209 >> 1) & 1;
    case 16: return o.flags_208 >> 7;
    case 17: return o.flags_209 & 1;
    case 18: return (o.flags_209 >> 2) & 1;
    case 19: return (o.flags_209 >> 3) & 1;
    case 20: return (o.flags_209 >> 4) & 1;
    default: return -1;                                                           // B12 with the current bit
    }
}

void model_material_state_option_sync(PassUnit& unit, uint32_t n) {
    const int32_t count = pass_unit_material_count(unit);                         // vfunc +0xc8
    if (count < 1) return;
    const uint32_t bit = 1u << (n & 31);                                          // lsl w22, w8, w19
    for (uint64_t m = 0; m != (uint32_t)count; m++) {
        uint32_t value;
        if (unit.material_flag_fn != kUnitMaterialFlagDefault) {
            value = call_unit_material_flag(unit.material_flag_fn, unit, (int32_t)m, n);
        } else {
            const int32_t mi = (int32_t)m;                                        // sxtw x11, w21
            const ViewParamMaterial* mat = unit.material_pointers ? unit.material_pointers[mi]
                                                                  : &unit.materials[mi];
            PassMaterialSet& s = *unit.material_set;
            const uint32_t state = s.materials[mi].state;
            value = (state & bit) != 0;                                           // cset ne
            if (n <= 24) {                                                        // cmp w19, #0x18; b.hi
                const ShadingParamCache& o = *mat->shading->params;               // [[material]+0x88]
                if (n == 24) {                                                    // B34: clear only
                    if (state & bit) {
                        s.materials[m].state = state & ~bit;
                        mark_material(s, (int64_t)m);
                    }
                    continue;
                }
                const int32_t v = material_option_value(o, n);
                if (v >= 0) value = (uint32_t)v;
            }
        }
        PassMaterialSet& s = *unit.material_set;                                  // [x20+0x38] (re-read after the
        const uint32_t state = s.materials[m].state;                              //   vfunc)
        if ((value & 1) != ((state & bit) != 0)) {                                // B12
            s.materials[m].state = (value & 1) ? state | bit : state & ~bit;     // csel
            mark_material(s, (int64_t)m);
        }
    }
}

bool instance_setup_entry(PassUnit& unit) {
    if (instance_setup_skip_unit(unit)) return false;                             // cbnz x0 -> 0x8051506c
    model_unit_actor_info_flags(unit);
    model_material_state_option_sync(unit, 2);
    model_material_state_option_sync(unit, 3);
    model_material_state_option_sync(unit, 0x14);

    // 4. variant flag 0 per material and view (0x80513568..0x80513600)
    const int32_t materials = pass_unit_material_count(unit);
    if (materials >= 1)
        for (int32_t m = 0; m != materials; m++) {
            if (pass_unit_view_count(unit) < 1) continue;
            int32_t v = 0;
            do {
                const uint32_t r = pass_unit_variant_value(unit, m, 0, v);
                model_variant_flag_set(*unit.material_set, m, 0, r & 1, v);       // [x19+0x38] re-read
                v++;
            } while (v < pass_unit_view_count(unit));
        }

    // 5. variant flag 4 in every view (0x80513604..0x80513634)
    PassMaterialSet& set = *unit.material_set;
    const uint16_t n = set.material_count;                                        // ldrh w21, [x20, #0x1c]
    if (n == 0) return true;
    for (uint32_t i = 0; i != n; i++) model_variant_flag_set(set, (int32_t)i, 4, 1, kAllViews);

    // 6. the clears (0x80513638..0x80513980): one pass per bit, the set re-read before each
    for (int b = MaterialFlag::kPassFirstBit; b <= MaterialFlag::kPassLastBit; b++) {
        PassMaterialSet& s = *unit.material_set;
        const uint16_t c = s.material_count;
        if (c == 0) return true;                                                  // cbz -> 0x80513984
        for (uint32_t k = 0; k < c; k++) {
            const uint32_t w = s.materials[k].flags;
            if ((w >> b) & 1) {
                s.materials[k].flags = w & ~(1u << b);
                mark_material(s, k);
            }
        }
    }
    for (int b = 0; b <= 6; b++) {
        PassMaterialSet& s = *unit.material_set;
        const uint16_t c = s.material_count;
        if (c == 0) return true;
        for (uint32_t k = 0; k < c; k++) {
            const uint16_t h = s.materials[k].pass_flags;                         // ldrh [x11, #0xe]
            if ((h >> b) & 1) {
                s.materials[k].pass_flags = (uint16_t)(h & ~(1u << b));
                mark_material(s, k);                                              // +4 |= 2
            }
        }
    }
    return true;
}

}  // namespace hr::port::model
