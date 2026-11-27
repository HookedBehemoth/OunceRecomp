// Verified against 0x835c1d10 .. 0x835c21a0, 0x835c21b0 .. 0x835c236c, 0x835c2370 .. 0x835c2540, 0x835c2550 ..
//   0x835c2668 (and the inlined copy of 0x834bca90 .. 0x834bcd5c) by line on 2026-11-27: 0 deviations fixed, 1 listed
//   (on the literal form, hr/port/ccs_model_sphere.{h,cpp} and hr/port/ccs_cascade_mask.{h,cpp}; this file is its
//   readability pass, object code identical: work/handover/tools/port_neutral.py)
//   The inlined occluder test 0x835c1efc..0x835c2148 compared with cull_occluder_sphere_test 0x834bca90 instruction by
//   instruction: the same operations (its in-function -z - r is this caller's nearest depth); mode 2's s0 is
//   f[O+0x6a0] here and r there, not read by the mode hooks.
//   Listed: an occluder mode other than 0, 1, 2 leaves the rectangle at fp-0x18 (the stack's prior contents, unknown);
//     the port passes cull_occluder_sphere_test's default (zeros).
//
// Translation unit: 0x835c1d10..0x835c2668, four neighbouring functions (0 functions between): the model sphere's
// view test and the three cascade masks. Likely original unit (I): the view-record cull helpers of the model view
// loop (the cull subsystem's "model culler" class).
//
// The view loop's leaf tests on a view record R. cull_model_sphere_view_test (293 instructions; 10 call sites, the
// model view loop's entries with index bit 4, inlined in cull_cpu_shapes's copies 19 / 27 / 51) tests a model's world
// sphere against the view: near, the 4 side planes, the occluder, then the second camera. The cascade masks set R's
// cascade bits 5..8: cull_cascade_mask_box / _sphere for the model view loop (index bit 3 without bit 5), through the
// cascade set's pointer-to-member test (the default inlined), cull_cascade_mask_instance for the per-view instance
// cull's entries with group bit 3 (no member pointer).
//
// The cascade objects here mirror the same engine objects as SunShadow / ShadowContext in cull/cascade_box.h with a
// different host layout (the planes by pointer); each port keeps the layout it was verified with.
#pragma once

#include <cstdint>

#include "port/cull/occluder_sphere.h"
#include "port/cull/types.h"

namespace hr::port::cull {

/// A cascade's planes E ([S+0x390] + 0x628·c)
struct CascadePlanes {
    uint32_t plane_count = 0;              // +0x490
    const float (*planes)[4] = nullptr;    // +0x494 + 0x10·j: (nx, ny, nz, d); index 0..23 (j >= 24 reads plane 0)
};

/// The cascade set S of a view (0x15d0 bytes each; also the object `this` a member pointer adjusts to; game logic,
/// the shadow setup, writers unknown)
struct CascadeSet {
    uint64_t box_test_fn = 0;                  // +0x1c0: the box test's member pointer: the function or the vtable offset
    int64_t box_test_adj = 0;                  // +0x1c8: this = S + (adj >> 1); bit 0: virtual
    uint64_t sphere_test_fn = 0;               // +0x1d0: the sphere test's
    int64_t sphere_test_adj = 0;               // +0x1d8
    const CascadeSet* box_test_this = nullptr;     // S + (box_test_adj >> 1) (S itself when the adjustment is 0 or 1)
    const CascadeSet* sphere_test_this = nullptr;  // S + (sphere_test_adj >> 1)
    uint32_t cascade_count = 0;                // +0x250
    uint32_t planes_count = 0;                 // +0x388: cascade_planes' entries (an index at or past it reads entry 0)
    const CascadePlanes* cascade_planes = nullptr;   // +0x390
};

/// K = the calc context + 0xae0
struct CascadeContext {
    uint32_t set_count = 0;                    // +0x278: a view at or past it uses set 0
    const CascadeSet* sets = nullptr;          // +0x280
    const float* skip_limits = nullptr;        // +0x2a8 + 8i: the cascade's limit (one float every 8 bytes:
                                               // skip_limits[2i]); s <= it skips cascade i (meaning unknown)
};

/// Hook (virtual): [[self] + slot], the vtable entry a member pointer with adjustment bit 0 names
uint64_t cascade_vtable_slot(const CascadeSet* self, uint64_t slot);

/// Hook: a non-default cascade test fn(self, x1 = the box (lo, hi) or the sphere, w2 = a4, w3 = the skip mask) -> the
/// cascade bits (w0)
uint32_t call_cascade_test(uint64_t fn, const CascadeSet* self, const float* shape, uint32_t a4, uint32_t mask);

/// cull_model_sphere_view_test 0x835c1d10: z (s0) the sphere's view depth (the caller's T+0x60), s (x1) the world
/// sphere (x, y, z, r), flags (w2) the cull flags (CullFlag::kOccluderBit). w3 (the LOD count) is not read.
void cull_model_sphere_view_test(float z, ViewCullRecord& r, const float s[4], uint32_t flags);

/// cull_cascade_mask_sphere 0x835c21b0: sph = (x, y, z, r), s = the record's screen size
void cull_cascade_mask_sphere(float s, ViewCullRecord& r, const CascadeContext& k, const float sph[4], uint32_t a4);

/// cull_cascade_mask_box 0x835c2370: box = (lo x, y, z, hi x, y, z), s = 1.0 from its callers
void cull_cascade_mask_box(float s, ViewCullRecord& r, const CascadeContext& k, const float box[6], uint32_t a4);

/// cull_cascade_mask_instance 0x835c2550: sph = the instance's sphere (x, y, z, r), s = its record's screen size
void cull_cascade_mask_instance(float s, ViewCullRecord& r, const CascadeContext& k, const float sph[4]);

}  // namespace hr::port::cull
