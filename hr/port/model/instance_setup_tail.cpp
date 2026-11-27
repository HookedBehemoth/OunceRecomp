// Verified (see instance_setup_tail.h) by line on 2026-11-27: model_instance_setup 0x80514f74..0x80515084 and
// f_80513080 0x80513080 (whole)
#include "port/model/instance_setup_tail.h"

#include "port/model/cascade_mask.h"
#include "port/model/instance_setup_entry.h"
#include "port/model/material_param_by_name.h"
#include "port/model/setup_hooks.h"
#include "port/model/shape_item_init.h"
#include "port/model/shape_pass_bits.h"
#include "port/model/view_param_set.h"

namespace hr::port::model {

bool override_name_equal(const char* a, const char* b) {
    if (a == b) return true;                                                      // cmp x8, x9; b.eq
    uint32_t n = kNameCompareLimit;
    for (;;) {
        const uint8_t x = (uint8_t)*a++, y = (uint8_t)*b++;                      // ldrb [x8], #1; ldrb [x9], #1
        if (x != y) return false;
        if (x == 0) return true;                                                  // cbz w11
        if (--n == 0) return false;                                               // subs; b.eq
    }
}

namespace {

/// The items of the listed shapes lose kOccluder (0x80516454..0x80516568, 0x80516588..0x805166ec)
template <int N>
void clear_listed_shapes(ModelUnitSetup& model, const OverrideName (&list)[N]) {
    const int32_t count = model_shape_item_count(model);                          // vfunc +0x1e8
    if (count < 1) return;
    for (uint64_t i = 0; i != (uint32_t)count; i++) {
        const ShapeResourceObject* sr = model.shape_entries[i].shape->resource;   // [[+0x100]+0x70i]+0x48
        const uint32_t h = sr->name_hash;                                         // +0x68c
        for (int k = 0; k < N; k++) {
            if (h != list[k].hash) continue;
            if (override_name_equal(sr->name, list[k].text))                      // +0x680
                model.items[i]->path_flags &= ~ItemPathFlag::kOccluder;           // and #0xffffff7f
            break;
        }
    }
}

}  // namespace

void instance_setup_scene_overrides(ModelUnitSetup& model) {
    const ModelFileInfo* file = model.model_file->info;                           // [[x25+0xd8]+0x60]
    const uint32_t h = file->name_hash;                                           // +0x3dc
    if (h == kTempleOfTimeInside.hash) {
        if (!override_name_equal(file->name, kTempleOfTimeInside.text)) return;
        const int32_t count = model_shape_item_count(model);                      // blr +0x1e8
        if (count < 1) return;
        for (uint64_t i = 0; i != (uint32_t)count; i++)                           // ubfiz x9, x0, #3, #0x20
            model.items[i]->path_flags &= ~ItemPathFlag::kOccluder;               // [x25+0x158] re-read, no null test
    } else if (h == kGerudoFortressRoom.hash) {
        if (override_name_equal(file->name, kGerudoFortressRoom.text)) clear_listed_shapes(model, kGerudoShapes);
    } else if (h == kGerudoSwitchShutter.hash) {
        if (override_name_equal(file->name, kGerudoSwitchShutter.text))
            model.query_flags = (uint16_t)(model.query_flags & ~kQueryFlagBit4);  // and #0xffffffef
    } else if (h == kShadowTempleRoom14.hash) {
        if (override_name_equal(file->name, kShadowTempleRoom14.text))
            clear_listed_shapes(model, kShadowTempleShapes);
    }
}

void instance_setup_cascade_masks(PassUnit& unit, ModelUnit& mu, const InstanceSetupTailInputs& in) {
    if (!in.cascade_masks) return;                                                // tbz w8, #1 -> 0x80515050
    model_cascade_mask_build(*in.quality, unit, in.box);                          // ([env+0xb30], x19, x29 - 0x20)
    uint32_t f = unit.info->flags;                                                // ldr w9, [x22, #0x88]
    if (!(f & kInfoPassFlag0Bits)) return;                                        // tst #0xc000
    PassMaterialSet& s = *unit.material_set;                                      // [x19+0x38]
    const uint16_t n = s.material_count;
    if (n != 0) {                                                                 // cbz -> 0x80515ba8 (w9 kept)
        for (uint32_t k = 0; k < n; k++) {
            const uint16_t h = s.materials[k].pass_flags;                         // ldrh +0xe
            if (h & 1) continue;
            s.materials[k].pass_flags = (uint16_t)(h | 1);                        // 0x80516050
            s.flags |= kMaterialSetRebuild;                                       // ldrb +0x21; orr #1
            s.materials[k].flags |= MaterialFlag::kRebuild;                       // [x8+8] re-read; orr #2
        }
        f = unit.info->flags;                                                     // re-read at 0x80515ba4
    }
    if (!(f & kInfoShadowAlphaBit)) return;                                       // tbz w9, #0xf
    const int32_t count = pass_unit_material_count(unit);                         // vfunc +0xc8
    if (count >= 1)
        for (int32_t m = 0; m != count; m++) model_material_fade_set(unit, m, 0, 0.0f);   // x1 = [sp+0x28]
    model_unit_material_param_set_by_name(mu, 0.0f, in.shadow_alpha_name);        // (x0 unit, s0 0, x1 [g_84caa1a8])
}

void instance_setup_tail(ModelUnitSetup& model, PassUnit& unit, ModelUnit& mu, const InstanceSetupTailInputs& in) {
    // 1., 2. (0x80515f50, 0x80515de4..0x80515ed0)
    if (in.deform_type0 & 1)
        model_view_param_set(model, kViewParamDeform0, in.setup_address + kSetupDeform0Value, 0);
    if (in.deform_type1 & 1)
        model_view_param_set(model, kViewParamDeform1, in.setup_address + kSetupDeform1Value, 0);

    // 3. (0x80514f80..0x80515024 and the out-of-line blocks)
    instance_setup_scene_overrides(model);

    // 4.
    instance_setup_cascade_masks(unit, mu, in);

    // 5. (0x80515050..0x80515068)
    model_lod_table_write(*in.setup, model, *in.lod_info);
    model_instance_setup_finish(in.setup_address, unit);
}

namespace {

/// Every view cache's rebuild byte gets bit 0 (0x805130d0..0x805130f8 and its copies)
void mark_view_caches(PassMaterialSet& s) {
    if (s.view_count == 0) return;
    uint64_t off = kViewCacheRebuildOffset;
    uint64_t i = 0;
    do {
        s.view_caches[off] |= 1;                                                  // [x21] re-read per view
        off += kViewCacheStride;
        i++;
    } while (i < s.view_count);                                                   // ldrb +0x20 re-read; b.lo
}

/// The far item's writes (0x805131d4..0x80513228, 0x8051324c..0x8051329c)
void mark_far_item(PassShape& item) {
    item.flags = (uint16_t)((item.flags & kItemFarKeep) | kItemFar);              // bfxil w9, w8, #0, #0xe
    if (item.unit == nullptr) return;
    PassMaterialSet* s = item.unit->material_set;                                 // [[item+8]+0x38]
    if (s == nullptr) return;
    mark_view_caches(*s);
}

}  // namespace

void model_instance_setup_finish(uint64_t setup_address, PassUnit& unit) {
    PassMaterialSet& set = *unit.material_set;                                    // [x1+0x38]
    set.unk_18 = 0;
    if (set.flags & kMaterialSetRebuild) {
        model_shape_pass_bits_build(set, unit);
        set.flags = (uint8_t)(set.flags & ~kMaterialSetRebuild);                  // and #0xfe
        mark_view_caches(set);
    }

    const PassMaterialSet& s = *unit.material_set;                                // re-read at 0x805130fc
    const bool link = (s.summary & kSummaryLinkBit) || (s.pass_flags_any & kPassFlagsLinkMask);
    unit.setup_link = link ? setup_address + kSetupLinkOffset : 0;                // str x8, [x19, #0x80]
    const uint32_t info_flags = unit.info->flags;                                 // [[[x19+0x78]+0x18]+0x88]

    PassUnit* cast = pass_unit_model_cast(unit);
    if (cast == nullptr) return;
    const int32_t count = cast->shape_count_fn == kUnitShapeCountDefault          // blr +0x1e8
                              ? (int32_t)cast->shape_count
                              : call_unit_shape_count(cast->shape_count_fn, *cast);
    if (count < 1) return;
    const bool all = (info_flags & kInfoAllItemsFar) != 0;                        // tbnz w20, #0x14
    for (uint64_t k = 0; k != (uint32_t)count; k++) {
        PassShape* item = cast->shapes[k];                                        // [x19+0x158] re-read
        if (item == nullptr) continue;
        const MaterialResource* res = item->material_resource;                    // +0x70
        if (all) {
            material_option_bool(res, &kOptionFarMaterial);                       // the result unused
            mark_far_item(*item);
        } else {
            const uint8_t b = res->unk_15b;                                       // read before the call
            if ((material_option_bool(res, &kOptionFarMaterial) & 1) || b == kResource15bFar) mark_far_item(*item);
        }
    }
}

}  // namespace hr::port::model
