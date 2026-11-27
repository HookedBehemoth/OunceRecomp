// Verified against 0x809cdb90 .. 0x809cdee8 by line on 2026-11-27: 0 deviations fixed
// The depth shadow set's init (f_809cdb90 0x809cdb90); the overview is in shadow/depth_shadow_set_init.h.
#include "port/shadow/depth_shadow_set_init.h"

namespace hr::port::shadow {

namespace {

/// The engine's g_84ca2d48 table (0x83f0f780)
constexpr int32_t kMatrixCalcTypes[MatrixCalcType::kCount] = {MatrixCalcType::kType0, MatrixCalcType::kType1,
                                                              MatrixCalcType::kType2};

/// The config's calc type as the set keeps it: 2 stays 2, 1 stays 1, anything else 0 (cmp #1; cset eq; cmp #2;
/// csel eq)
int32_t set_calc_type(int32_t v) {
    const int32_t is_one = v == MatrixCalcType::kType1 ? 1 : 0;
    return v == MatrixCalcType::kType2 ? v : is_one;
}

/// The record's calc type from the set's (an index at or past the table's count reads entry 0: csel lo, unsigned)
int32_t record_calc_type(int32_t v) {
    const uint32_t i = (uint32_t)v < MatrixCalcType::kCount ? (uint32_t)v : 0;
    return kMatrixCalcTypes[i];
}

}  // namespace

/// Phases: the light parameter objects and the arrays (0x809cdbb0..0x809cdc80); the per-cascade limits
/// (0x809cdc84..0x809cdd04: A+0x2a8 + 8k, the skip limits of cull_cpu_shapes' cascade tests, set once here); then
/// per sun shadow its arrays, delegate, cascade count, records' calc types, splits and margins (0x809cdd08..).
void depth_shadow_set_init(DepthShadowSet& set, uint32_t count, const DepthShadowConfig& config, const void* module,
                           void* heap) {
    const int32_t cascade_num = config.cascade_num;                        // w25 (0x809cdbb4; not re-read for the gate)
    set.unk_118 = 0;
    const uint32_t cascades = cascade_num >= 2 ? 4u : 1u;                  // csinc w23, w8 (4), wzr, ge
    depth_shadow_light_param_init(&set, 0x88, "light_name");               // 0x809cdc14
    depth_shadow_light_param_init(&set, 0xd0, "light_type");               // 0x809cdc48
    sun_shadow_views_alloc(&set, count, heap);
    depth_shadow_array_48_alloc(&set, count, cascades, heap);
    depth_shadow_array_58_alloc(&set, count, cascades, heap);
    const int32_t cascades_arg = (int32_t)cascades;                        // str w23, [sp, #0x20]
    // 0x809cdc84..0x809cdd04: the per-cascade limits
    for (int k = 0; k < 4; k++) {
        set.limits[k].refvalue_threshold = config.refvalue_threshold[k];
        set.limits[k].matrix_calc_type = set_calc_type(config.matrix_calc_type[k]);
    }
    const int32_t n = set.shadow_count;                                    // ldrsw x8, [x22, #0x38]
    if (n == 0) return;                                                    // cbz
    SunShadowView* const views = set.shadows;
    // the loop runs while the byte offset is not the end (smull n · 0x15d0; 64-bit wrap-around, as the engine's
    // registers): n views for n > 0
    const uint64_t end = (uint64_t)((int64_t)n * 0x15d0);
    for (uint64_t off = 0; off != end; off += 0x15d0) {                    // 0x809cdd30..0x809cdec4
        SunShadowView& F = views[off / 0x15d0];
        sun_shadow_view_arrays_init(&F, &cascades_arg, heap);
        F.delegate_storage.adjust = 0;                                     // +0x15c0
        F.unk_3e8 = 0;
        F.delegate = &F.delegate_storage;                                  // +0x15a0 = F+0x15a8
        F.delegate_storage.object = module;                                // +0x15b0
        F.delegate_storage.function = kCascadeJobCall;                     // +0x15b8
        F.delegate_storage.vtable = kCascadeDelegateVtable;                // +0x15a8
        const uint32_t records = F.record_count;                           // ldr w9, [x23, #0x388]
        F.unk_468 = config.unk_1bf8;
        int32_t c = config.cascade_num;                                    // re-read (0x809cdd84)
        c = c < (int32_t)records ? c : (int32_t)records;                   // csel lt (signed)
        F.cascade_count = c > 1 ? c : 1;                                   // csinc gt
        F.unk_488 = 1;
        F.records[0].matrix_calc_type = record_calc_type(set.limits[0].matrix_calc_type);   // record 0 always
        F.cascade_near[0] = config.cascade_near[0];
        F.near_far_margin[0] = config.near_far_margin;
        if (cascade_num >= 2) {                                            // b.lt (signed, the entry's load)
            // record k when the record count is above k (unsigned, cset hi / csel hi), else record 0
            F.records[F.record_count > 1 ? 1 : 0].matrix_calc_type = record_calc_type(set.limits[1].matrix_calc_type);
            F.cascade_near[1] = config.cascade_near[1];
            F.near_far_margin[1] = config.near_far_margin;
            F.records[F.record_count > 2 ? 2 : 0].matrix_calc_type = record_calc_type(set.limits[2].matrix_calc_type);
            F.cascade_near[2] = config.cascade_near[2];
            F.near_far_margin[2] = config.near_far_margin;
            F.records[F.record_count > 3 ? 3 : 0].matrix_calc_type = record_calc_type(set.limits[3].matrix_calc_type);
            F.cascade_near[3] = config.cascade_near[3];
            F.near_far_margin[3] = config.near_far_margin;
        }
        F.cascade_near[F.cascade_count] = config.cascade_far;              // ldrsw: the split past the last cascade
    }
}

}  // namespace hr::port::shadow
