// Verified against 0x80732f40 .. 0x80733108 by line on 2026-11-27: 0 deviations fixed
// The sun shadow's cascade ranges and class functions: sun_shadow_cascade_ranges 0x80732f40..0x80733108, whole
// (114 instructions). Caller: sun_shadow_view_update 0x80731040 (per frame and view, the module's vtable +0x28).
//
// Translation unit: 0x80731040..0x80733620 (sun_shadow_view_update, cascade_planes_build 0x80731c40, this function,
// sun_shadow_cascade_setup 0x80733120: adjacent; only this one is ported here). Likely original unit (I): the
// "aglsdw" depth shadow's per-view fit.
//
// It clamps F's cascade count to 1..record count, sets up each cascade record from the splits and margins (cascade 0
// [split 0, split 1 + margin 0], cascade k >= 1 [split k - margin k, split k+1 + margin k], no far margin for the
// last cascade), and then picks F's box and sphere class functions (F+0x1c0 / +0x1d0, the pointers to member that
// cull_cpu_shapes' per-shape cascade test and the model-level cascade masks call or inline) by F's bounding calc type.
#pragma once

#include <cstdint>

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

// ---- hooks ----------------------------------------------------------------------------------------------------

/// sun_shadow_cascade_setup 0x80733120 (s0 near, s1 far, s2 F's same-point epsilon, x0 the record, x1 F+0x152c,
/// x2 / x3 the ranges' x1 / x2): one cascade record (planes, light basis, fit). Ported on typed models as
/// shadow/sun_shadow_cascade_setup.h cascade_record_setup (an adapter maps this hook to it)
void sun_shadow_cascade_setup(float near_distance, float far_distance, float epsilon, CascadeFitRecord* record,
                              void* fit_state, const void* a1, const void* a2);

// ---- the class functions (code addresses; adrp + add at 0x80733050..0x80733100) ----------------------------------

/// BoundingCalcType::kPlanesOnly: the plane tests only. These are the defaults cull_cpu_shapes and the
/// model-level cascade masks inline (g_84cb5920 / g_84cb5928 hold them)
constexpr uint64_t kBoxTestPlanes = 0x83565d60u;
constexpr uint64_t kSphereTestPlanes = 0x83565e40u;
/// BoundingCalcType::kType0: the plane tests and a bounds accumulation (f_83566580, f_83565f90)
constexpr uint64_t kBoxTestType0 = 0x83565ac0u;
constexpr uint64_t kSphereTestType0 = 0x83565bf0u;
/// BoundingCalcType::kType1 with F+0x1528 == 1 (not read)
constexpr uint64_t kBoxTestType1Alt = 0x83565260u;
constexpr uint64_t kSphereTestType1Alt = 0x835653f0u;
/// BoundingCalcType::kType1 otherwise: the plane tests, then the record's member function (record +0x38 / +0x48)
/// and f_83566090 on the record per cascade that passed
constexpr uint64_t kBoxTestType1 = 0x835657b0u;
constexpr uint64_t kSphereTestType1 = 0x83565940u;
/// Any other type: no plane test (every cascade not skipped passes; f_83565f10 / f_83565f50)
constexpr uint64_t kBoxTestAll = 0x83565f10u;
constexpr uint64_t kSphereTestAll = 0x83565f50u;

/// sun_shadow_cascade_ranges (F, a1, a2)
void sun_shadow_cascade_ranges(SunShadowView& f, const void* a1, const void* a2);

}  // namespace hr::port::shadow
