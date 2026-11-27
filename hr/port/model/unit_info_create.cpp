// Verified against f_8051a590 0x8051a590..0x8051a770 by line on 2026-11-27: 0 deviations fixed
// f_8051a590 unit_info_create; the overview is in model/unit_info_create.h. Exactness: the material count is tested
// signed (b.lt #1) and used as an unsigned 32-bit count (12·n from ubfiz / add uxtw); on the records' failure the
// existing count is read with ldrsw (0 for a new Q); +0x28 / +0x30 / +0x90 are x stores of 0xffffffff (the word
// after each is 0).
#include "port/model/unit_info_create.h"

#include "port/model/instance_setup_options.h"
#include "port/model/setup_hooks.h"

namespace hr::port::model {

void unit_info_defaults(UnitInfoLod& q, uint64_t word_8) {
    q.material_count = 0;                                                 // str wzr [+0x10]
    q.materials = nullptr;                                                // stp xzr, xzr [+0x18]
    q.display_radius = 0; q.half_diagonal = 0;                            //   (+0x20)
    q.unk_3c = 0;
    for (float& d : q.max_deviation) d = 0;                               // +0x48 (x), +0x50..+0x7f, +0x80 (w)
    q.unk_8c[3] = 0;                                                      // strb [+0x8f]
    q.deviation_mode = 0; q.flags = 0; q.unk_8c[0] = q.unk_8c[1] = q.unk_8c[2] = 0;   // stur xzr [+0x87]
    q.vtable = kUnitInfoVtable; q.unk_8 = word_8;                         // stp x8, x9 [+0]
    q.lod_start_dist_coef = 1.0f; q.lod_max_level_dist_scale = 1.0f;                                     // x 0x3f8000003f800000
    q.unk_28 = -1; q.unk_2c = 0;                                          // stp x8, x8 [+0x28] (x8 = 0xffffffff)
    q.unk_30 = -1; q.lod_distance = 0;
    q.unk_90 = -1; q.unk_94 = 0;                                          // str x8 [+0x90]
    q.unk_84 = 0xff; q.cube_map_level = 0xff;                             // strh 0xffff [+0x84]
    q.force_level_ride = 0xff;                                            // strb 0xff [+0x86]
}

UnitInfoLod* unit_info_create(ModelUnitSetup& model, Allocator* allocator) {
    // -- 0x8051a5ac..0x8051a604, 0x8051a710..0x8051a71c
    ModelInfoHolder* holder = model.info_holder;                          // ldr x23 [x0+0x78] (before the calls)
    UnitInfoLod* q = unit_info_alloc(allocator);
    unit_info_defaults(*q, unit_info_word_8());

    // -- 0x8051a668..0x8051a6f0, 0x8051a720..0x8051a770
    const int32_t count = model_material_count(model);                    // blr [[x21]+0xc8]
    if (count >= 1) {
        UnitInfoMaterial* records = unit_info_materials_alloc(allocator, uint32_t(count));
        UnitInfoMaterial* end;
        bool clear = true;
        if (records != nullptr) {
            for (uint32_t k = 0; k != uint32_t(count); k++) {
                records[k].unk_0 = 1.0f;                                  // str x 0x3f800000 [+0]
                records[k].unk_4 = 0;
                records[k].unk_8 = 0;                                     // strh wzr [+8]
            }
            q->material_count = count;
            q->materials = records;
            end = records + uint32_t(count);
        } else {
            const int64_t n = q->material_count;                          // ldrsw [+0x10]
            if (int32_t(n) == 0) clear = false;                           // cbz w8
            records = q->materials;
            end = records + n;                                            // smaddl
        }
        if (clear) {
            UnitInfoMaterial* r = records;
            do {
                r->unk_8 = 0;                                             // strh wzr [+8]
                r++;
            } while (r != end);
        }
    }

    // -- 0x8051a6f4
    holder->info = q;
    return q;
}

}  // namespace hr::port::model
