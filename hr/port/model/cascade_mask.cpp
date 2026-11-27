// Verified against 0x805100d0 .. 0x805108c8 by line on 2026-11-27: 0 deviations fixed
#include "port/model/cascade_mask.h"

#include <cfloat>

#include "port/model/shape_pass_bits.h"
#include "port/model/variant_flag.h"

namespace hr::port::model {

namespace {

/// The comparisons are the engine's: `a <= b` is fcmp + b.hi / csel hi (NaN: false), `!(a < b && c < d)` is
/// fcmp + fccmp #0, mi + csel mi (NaN: true)

/// fcmp a, b; fcsel a, b, gt
inline float max_gt(float a, float b) { return a > b ? a : b; }

/// The largest of three extents as the code picks it (0x805101c0..0x805101dc, 0x8051079c..0x805107b4)
inline float largest(float ex, float ey, float ez) {
    const float xz = max_gt(ex, ez);
    const float yz = max_gt(ey, ez);
    return ex > ey ? xz : yz;
}

/// Cascade c's per-shape keep test: the size or its ratio reaches the thresholds
inline bool shape_reaches(const ShadowQuality& q, int c, float size, float ratio) {
    return !(size < q.min_extent[c] && ratio < q.min_ratio[c]);
}

/// The per-shape cascade bits of one size (0x8051042c..0x8051049c, 0x805107c8..0x8051083c): cascade c is tested only
/// when the model's extent reaches min_extent[c]
uint32_t shape_cascades(const ShadowQuality& q, float model_extent, float size, float ratio) {
    uint32_t bits = 0;
    for (int c = 0; c < kQualityCascades; c++)
        if (q.min_extent[c] <= model_extent && shape_reaches(q, c, size, ratio)) bits |= 1u << c;
    return bits;
}

/// The shape's sphere (x, y, z, r) at sp+0x30 (0x805103b4..0x8051040c, 0x80510528..0x80510580)
void shape_sphere(PassShape& shape, float out[4]) {
    out[0] = out[1] = out[2] = out[3] = 0;                                 // stp xzr, xzr, [sp, #0x30]
    const PassUnit& owner = *shape.unit;                                   // [shape+8]
    if (owner.sphere_override) {                                           // [owner+0x60] != owner + 0x68
        for (int i = 0; i < 4; i++) out[i] = owner.sphere_override[i];
        return;
    }
    if (shape.sphere_get != kShapeSphereGetDefault) {                      // [[shape]+0x40] != [g_84cb5d80]
        call_shape_sphere_get(shape.sphere_get, shape, out);
        return;
    }
    const float* s = owner.shape_records[shape.record].world_sphere;       // umaddl h18, 0x70; ldr [+0x38]
    out[0] = s[0];
    out[1] = s[1];
    out[2] = s[2];
    out[3] = s[4];                                                         // ldr s0, [x8, #0x10]
}

/// The shapes of material k, each sphere's diameter (0x80510384..0x805104bc)
uint32_t per_shape_spheres(const ShadowQuality& q, PassUnit& unit, int64_t k, float extent, float inv_extent) {
    uint32_t bits = 0;
    int32_t n = call_unit_shape_count(unit.shape_count_fn, unit);
    if (n < 1) return 0;
    for (int32_t i = 0; i < n;) {
        PassShape* shape = call_unit_shape_get(unit.shape_get_fn, unit, i);
        if (shape && k == shape->material) {                               // cmp x21, x8
            float s[4];
            shape_sphere(*shape, s);
            const float size = s[3] + s[3];                                // fadd s0, s0, s0
            const float ratio = size * inv_extent;
            bits |= shape_cascades(q, extent, size, ratio);
        }
        i++;
        n = call_unit_shape_count(unit.shape_count_fn, unit);
    }
    return bits;
}

/// The shapes of material k, the union of their sphere boxes (0x805104d8..0x80510840)
uint32_t per_shape_box(const ShadowQuality& q, PassUnit& unit, int64_t k, float extent, float inv_extent) {
    int32_t n = call_unit_shape_count(unit.shape_count_fn, unit);
    if (n < 1) return 0;
    float min_x = FLT_MAX, min_y = FLT_MAX, min_z = FLT_MAX;               // s10, s14, s11
    float max_x = -FLT_MAX, max_y = -FLT_MAX, max_z = -FLT_MAX;            // s9, s13, s15
    for (int32_t i = 0; i < n;) {
        PassShape* shape = call_unit_shape_get(unit.shape_get_fn, unit, i);
        if (shape && k == shape->material) {
            float s[4];
            shape_sphere(*shape, s);
            const float hx = s[0] + s[3], hy = s[1] + s[3], hz = s[2] + s[3];   // 0x8051058c..
            const float lx = s[0] - s[3], ly = s[1] - s[3], lz = s[2] - s[3];
            const float ax = min_x > hx ? hx : min_x;                      // fcsel gt
            const float ay = min_y > hy ? hy : min_y;
            const float az = min_z > hz ? hz : min_z;
            const float bx = max_x < hx ? hx : max_x;                      // fcsel mi
            const float by = max_y < hy ? hy : max_y;
            const float bz = max_z < hz ? hz : max_z;
            min_x = ax > lx ? lx : ax;
            min_y = ay > ly ? ly : ay;
            min_z = az > lz ? lz : az;
            max_x = bx < lx ? lx : bx;
            max_y = by < ly ? ly : by;
            max_z = bz < lz ? lz : bz;
        }
        i++;
        n = call_unit_shape_count(unit.shape_count_fn, unit);
    }
    if (min_x > max_x || min_y > max_y || min_z > max_z) return 0;        // 0x80510774..0x8051078c b.gt
    const float size = largest(max_x - min_x, max_y - min_y, max_z - min_z);
    const float ratio = size * inv_extent;
    return shape_cascades(q, extent, size, ratio);
}

}  // namespace

void model_cascade_mask_build(const ShadowQuality& q, PassUnit& unit, const float box[6]) {
    const UnitInfo& info = *unit.info;                                     // [[unit+0x78]+0x18]
    const bool far_actors = (q.flags_8a & kShadowQualityFarActors) != 0;
    // 0x80510124..0x8051018c: a far actor casts nothing
    if ((info.flags & UnitInfoFlag::kFarActor) && !far_actors) {
        int32_t n = call_unit_material_count(unit);
        if (n < 1) return;
        for (int32_t k = 0; k < n;) {
            model_variant_flag_set(*unit.material_set, k, ViewEntryFlag::kParamCast, 0, kAllViews);
            model_variant_flag_set(*unit.material_set, k, ViewEntryFlag::kFarCast, 0, kAllViews);
            k++;
            n = call_unit_material_count(unit);
        }
        return;
    }
    // 0x80510194..0x80510210: the model's extent and mask
    const float extent = largest(box[3] - box[0], box[4] - box[1], box[5] - box[2]);
    uint32_t model_mask = 0;
    for (int c = 0; c < kQualityCascades; c++)
        if (q.min_extent[c] <= extent) model_mask |= 1u << c;
    uint32_t any = 0;                                                      // [sp+0x2c]
    int32_t count = call_unit_material_count(unit);
    if (count >= 1) {
        // 0x80510228..0x80510274
        const float inv_extent = 1.0f / extent;                            // fdiv
        const uint32_t last = (q.flags & ShadowQualityFlag::kThreeCascades) ? 2 : 3;   // cinc w8, w22, eq
        const uint32_t last_bit = 1u << last;
        const uint32_t cascades = last + 1;
        for (int64_t k = 0;;) {
            // 0x80510278..0x80510340: the material's cast flag in view 0
            const int64_t option = (uint64_t)k < info.option_count ? k : 0;   // cmp x21, x8; csel lo
            bool clear = false;
            PassMaterialSet* set = unit.material_set;
            if (!(set->materials[k].state & MaterialState::kCastMask) &&
                (set->views[k * set->view_count].flags & ViewEntryFlag::kCastMask)) {
                const MaterialOptions* options = info.options;             // ldr x24, [x23, #0x18]
                const uint32_t flag = call_unit_material_view_flag(unit, (int32_t)k, ViewEntryFlag::kParamCast, 0);
                model_variant_flag_set(*unit.material_set, (int32_t)k, ViewEntryFlag::kParamCast, flag & 1, 0);
                set = unit.material_set;
                const MaterialOptions& opt = options[option];
                if (set->materials[k].state & MaterialState::kSkipCascades) {
                    clear = true;                                          // tbnz w8, #3 -> 0x80510740
                } else if (!far_actors &&
                           (opt.shadow & MaterialShadowOption::kFarModelMaterial) == MaterialShadowOption::kFarModelMaterial) {
                    clear = true;                                          // bics; b.eq -> 0x80510740
                } else if (set->views[k * set->view_count].flags & ViewEntryFlag::kCastMask) {
                    // 0x80510348..0x80510648: the per-shape option
                    uint32_t h = opt.shadow;
                    uint32_t mask = (h & MaterialShadowOption::kModelShading) ? 0 : model_mask;
                    if ((h & MaterialShadowOption::kModelShading) && model_mask != 0) {
                        mask = model_mask;
                        const uint32_t qf = q.flags;
                        if (qf & ShadowQualityFlag::kPerShape) {
                            const uint32_t shapes = (qf & ShadowQualityFlag::kPerShapeBox)
                                                        ? per_shape_box(q, unit, k, extent, inv_extent)
                                                        : per_shape_spheres(q, unit, k, extent, inv_extent);
                            mask = shapes & model_mask;                    // 0x80510644
                            h = opt.shadow;                                // ldurh [x24, #8]
                        }
                    }
                    // 0x80510650..0x80510680: every cascade
                    if ((h & MaterialShadowOption::kAllCascades) ||
                        ((info.flags & UnitInfoFlag::kAllCascades) && q.unk_20 == 1))
                        for (uint32_t c = 0; c != cascades; c++) mask |= 1u << (c & 31);
                    // 0x80510684..0x805106b4: the last cascade options and the no-cast option
                    const uint32_t only_last = (h & MaterialShadowOption::kLastOnly) ? last_bit : 0xffffffffu;
                    const uint32_t not_last = (h & MaterialShadowOption::kNotLast) ? ~last_bit : 0xffffffffu;
                    mask = not_last & only_last & mask;
                    if ((q.flags & ShadowQualityFlag::kOptionNoCast) && (h & MaterialShadowOption::kNoCast)) mask = 0;
                    set = unit.material_set;                               // ldr x10, [x19, #0x38]
                    // 0x805106bc..0x805106f0: a per-shape class-1 material loses the last cascade
                    if ((h & MaterialShadowOption::kModelShading) && (q.flags & ShadowQualityFlag::kPerShapeClass1) &&
                        (mask & last_bit & 0xff) != 0) {
                        const uint32_t keep = (set->materials[k].state_class & 7) == 1 ? ~last_bit : 0xffffffffu;
                        mask &= keep;
                    }
                    // 0x805106f4..0x80510724: the material's mask (+0x12)
                    MaterialSetEntry& m = set->materials[(int64_t)(int32_t)k];   // smaddl w21
                    if (m.cascade_mask != (uint8_t)mask) {
                        m.cascade_mask = (uint8_t)mask;
                        set->flags |= kMaterialSetRebuild;
                        set->materials[(int64_t)(int32_t)k].flags |= MaterialFlag::kRebuild;
                    }
                    any |= mask;
                    if ((mask & 0xff) == 0) clear = true;                  // tst w9, #0xff; b.ne
                }
            }
            if (clear)                                                     // 0x80510740
                model_variant_flag_set(*unit.material_set, (int32_t)k, ViewEntryFlag::kParamCast, 0, kAllViews);
            k++;                                                           // 0x80510758
            count = call_unit_material_count(unit);
            if (k >= (int64_t)count) break;                                // cmp x21, w0, sxtw; b.ge
        }
    }
    // 0x80510848..0x80510890: the set's OR (+0x30); a change marks every material
    PassMaterialSet& set = *unit.material_set;
    if (set.cascade_mask_any != (uint8_t)any) {
        const uint32_t n = set.material_count;
        set.cascade_mask_any = (uint8_t)any;
        for (uint32_t i = 0; i != n; i++) {
            set.flags |= kMaterialSetRebuild;
            set.materials[i].flags |= MaterialFlag::kRebuild;
        }
    }
}

}  // namespace hr::port::model
