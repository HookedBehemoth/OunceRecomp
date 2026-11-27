// Verified against 0x80029240 .. 0x800292e8 by line on 2026-11-27: 0 deviations fixed
//   Bitwise against the image's code under qemu-aarch64 (300000 volumes × 64 boxes, NaN / inf / denormal lanes, plane
//   counts −2..6): work/re-scratch/p2/verify/ccs_shapes/ (arm2.c, host2.cpp).
//   The structs are filled, not memory images: the engine's plane is 0x20 bytes (the port's CullVolumePlane is
//   0x14), so a reader of engine memory sets planes[k].p = the 4 floats at V+0x20 + 0x20k, planes[k].d = f[V+0x30 +
//   0x20k] (k < 6), we0 = w[V+0xe0], we4 = w[V+0xe4]; never memcpy V onto CullVolume.
// The cull volume's box test: cull_frustum_aabb(V, box), 0x80029240..0x800292e4 (42 instructions).
//
// Result (w0): 1 when the box is not outside V, 0 when it is:
//   - with w[V+0xe4] != 0: 0 when any lane of V's min (V+0) is greater than the box's max (box+0x10), or any lane of
//     the box's min (box+0) is greater than V's max (V+0x10) (fcmgt over the 4 lanes x, y, z, w; NaN compares false);
//   - for each plane k < w[V+0xe0] (V+0x20 + 0x20k: the vec4 p at +0, the float d at +0x10): the point q takes the
//     box's min in each lane where p >= 0 (fcmge; NaN takes the max), else the max; s = ((p2·q2 + p0·q0) +
//     (p3·q3 + p1·q1)) + d (ext / fadd / faddp); 0 when s > 0 (an unordered s is inside).
//
// Callers: 14 bl sites (render_job_record 0x80084de0, draw_occlusion_helper, draw_state_polygon,
// draw_occlusion_gated, f_836063a0, cull_cpu_shapes 0x800a0964 / 0x800a0a60: hr/port/ccs_submesh_runs.cpp).
//
// Fields read (owner: the camera record's cull volume, V = [camera view + 0xf8 + 8k] in cull_cpu_shapes; its writer
// is U): V+0x00 min (vec4), V+0x10 max (vec4), V+0x20 + 0x20k the planes, w[V+0xe0] the plane count (signed; < 1:
// no plane), w[V+0xe4] the box test flag. The box (0x20 bytes): min vec4 at +0, max vec4 at +0x10.
#pragma once

#include <cstdint>

namespace hr::port {

/// The plane k of a cull volume (0x20 bytes in the engine: p at V+0x20 + 0x20k, d at V+0x30 + 0x20k, +0x14..+0x1f
/// not read; this struct is 0x14 bytes, fill it field by field)
struct CullVolumePlane {
    float p[4] = {};   // +0x00
    float d = 0;       // +0x10
};

/// A cull volume V (0xe8 bytes in the engine). U: the plane array's size; (0xe0 - 0x20) / 0x20 = 6 planes fit before
/// +0xe0, the port reads planes[k] for k < we0 and assumes we0 <= 6.
struct CullVolume {
    float min[4] = {};             // +0x00
    float max[4] = {};             // +0x10
    CullVolumePlane planes[6];     // +0x20
    int32_t we0 = 0;               // +0xe0
    uint32_t we4 = 0;              // +0xe4
};

/// A world-space box (0x20 bytes): min vec4, max vec4
struct CullBox {
    float min[4] = {};
    float max[4] = {};
};

/// The box half of the test (0x80029240..0x80029278); also cull_submesh_next_visible's (0x800a8238..0x800a8270)
bool cull_volume_box_outside(const CullVolume& v, const CullBox& b);

/// The plane half for one plane (0x800292a0..0x800292cc); true when the box is outside it
bool cull_volume_plane_outside(const CullVolumePlane& p, const CullBox& b);

/// cull_frustum_aabb: true (w0 = 1) when the box is not outside V
bool cull_frustum_aabb(const CullVolume& v, const CullBox& b);

}  // namespace hr::port
