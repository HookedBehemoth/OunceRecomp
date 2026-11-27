// Verified against 0x80029240 .. 0x800292e8 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/cull_frustum_aabb.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   Bitwise against the image's code under qemu-aarch64 (300000 volumes x 64 boxes, NaN / inf / denormal lanes, plane
//   counts -2..6): work/re-scratch/p2/verify/ccs_shapes/ (arm2.c, host2.cpp).
//
// Translation unit: 0x80029240..0x800292e8, one function far from any other ported one (the next, job_scheduler
// 0x8007fe60, lies 345 functions away). Likely original unit (I): the engine's frustum / bounding-volume math.
//
// The cull volume's box test, cull_frustum_aabb(V, box) (42 instructions). 14 call sites: render_job_record, the
// occlusion helpers, cull_cpu_shapes at 0x800a0964 / 0x800a0a60. The structs are filled, not memory images: the
// engine's plane is 0x20 bytes (CullVolumePlane is 0x14), so a reader of engine memory sets planes[k].normal = the 4
// floats at V+0x20 + 0x20k and planes[k].d = f[V+0x30 + 0x20k] (k < 6); never memcpy V onto CullVolume.
#pragma once

#include <cstdint>

namespace hr::port::cull {

/// Plane k of a cull volume (0x20 bytes in the engine: the vec4 at V+0x20 + 0x20k, d at V+0x30 + 0x20k, +0x14..+0x1f
/// not read; this struct is 0x14 bytes, fill it field by field)
struct CullVolumePlane {
    float normal[4] = {};   // +0x00: the plane's 4 lanes (x, y, z, w), multiplied with the box's p-vertex
    float d = 0;            // +0x10: added to the dot product
};

/// A cull volume V (0xe8 bytes in the engine; V = [camera view + 0xf8 + 8k] in cull_cpu_shapes, writer unknown).
/// (0xe0 - 0x20) / 0x20 = 6 planes fit before +0xe0; the test reads planes[k] for k < plane_count and assumes
/// plane_count <= 6.
struct CullVolume {
    float min[4] = {};             // +0x00: the volume's bounding box
    float max[4] = {};             // +0x10
    CullVolumePlane planes[6];     // +0x20
    int32_t plane_count = 0;       // +0xe0: signed; < 1 is no plane
    uint32_t test_box = 0;         // +0xe4: != 0: test the bounding box first
};

/// A world-space box (0x20 bytes): min vec4, max vec4
struct CullBox {
    float min[4] = {};   // +0x00
    float max[4] = {};   // +0x10
};

/// The bounding-box half of the test (0x80029240..0x80029278): true when the box lies outside V's box in one lane.
/// cull_submesh_next_visible runs the same instructions (0x800a8238..0x800a8270).
bool cull_volume_box_outside(const CullVolume& v, const CullBox& b);

/// The plane half for one plane (0x800292a0..0x800292cc): true when the box is outside the plane
bool cull_volume_plane_outside(const CullVolumePlane& p, const CullBox& b);

/// cull_frustum_aabb: true (w0 = 1) when the box is not outside V
bool cull_frustum_aabb(const CullVolume& v, const CullBox& b);

}  // namespace hr::port::cull
