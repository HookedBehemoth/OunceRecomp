// UNVERIFIED. The cascade record's box functions and the shadow body's plane clip: f_83566170 (83 instructions, whole),
// f_83566350 (119, whole) with f_835665b0 (42, whole); f_835671e0 (121, whole) with f_835673d0 (190), f_834a87f0 (34),
// f_835676d0 (143), f_83567910 (48), f_835679d0 (35) (whole). Test: hr/port/tests/shadow_body_clip/.
//
// The box functions are the record's pointer to member R+0x48 (sun_shadow_cascade_setup kFitBoxFn / kPlainBoxFn),
// called by cascade_record_fit (f_807329e0) with x1 the out box and x2 a caster box (min xyz, max xyz). Both build the
// box's 8 corners in the slice body's order ((min, min, min), (max, min, min), (max, min, max), (min, min, max), then
// the same at max y; a stack table):
// - f_83566170 (fit type 1): out[k] = light_view row (k mod 3) applied to the corner R+0x138 [k] (k < 3) or R+0x148
//   [k - 3] (signed words; an index outside 0..7 reads past the engine's table (U): the port reads corner 0);
// - f_83566350: VP = light_proj (R+0x188) times light_view (R+0x158) (cascade_record_fit's product form); out =
//   (FLT_MAX ×3, -FLT_MAX ×3), then per corner f_835665b0 (VP, corner) clamped to [-1, 1] per axis (fcsel gt / mi: a
//   NaN passes), min when out > v, max when out < v (ordered).
// f_835665b0 (out, 4x4 M, p): w = M row 3 · (p, 1); out row r = (M[r][0] / w) p.x + (M[r][1] / w) p.y + (M[r][2] / w)
//   p.z + M[r][3] / w (each element divided first).
//
// f_835671e0 (x0 the body R+0x80, x1 the plane (n, d)): every polygon of the current list is clipped into a fresh
// polygon of the other list (f_835673d0, keeping n · v - d <= 0), the cut points into a fresh 2-vertex segment of
// body+0; an empty result gives both back. Then f_835676d0 chains the segments into the cap polygon of the other list;
// when it built one the other list becomes current, and the list not current is cleared (its count 0). A list's
// fresh polygon: none past 16 polygons (count > 15), its vertices zeroed (memset of capacity · 12 bytes), count 0.
// f_835673d0 (out, segments, in, plane): per edge (v_i, v_(i+1) mod n) with d = n · v - d (the ARM compares: b.le and
// b.hi take a NaN): both > 0: nothing; both <= 0 (neither > 0 nor NaN): v_(i+1); v_i > 0 >= v_(i+1): the crossing
// (f_834a87f0 == 1) into out and segments, then v_(i+1); v_i <= 0 < v_(i+1): the crossing only.
// f_834a87f0 (segment a, b; plane; &t): 1 with t = (d - n · a) / (n · (b - a)) in [0, 1]; 3 with t = 0 when n · (b - a)
//   == 0 and d - n · a == 0; else 0.
// f_835676d0 (body, list): with 3+ segments, the trailing ones not of 2 vertices are dropped (none left of 2: count
//   1, no cap); a fresh polygon takes the last segment's two vertices, then the far end of each segment found by
//   f_83567910 at its current end, the segments counted down; its last vertex is dropped (it closes the loop).
// f_83567910 (segments, point): the last 2-vertex segment (from the end) with a vertex within the epsilon (f_835679d0)
//   is swapped to the end; its vertex index, -1 when none. f_835679d0 (body, polygon, point): the first vertex with
//   -eps <= v - p <= eps on every axis (ordered), eps = body+0xb0 (the record's same_point_epsilon R+0x130).
#pragma once

#include <cstdint>

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

/// f_835665b0 (x0 out, x1 the 4x4 rows, x2 the point; out may be the point)
void shadow_point_project(float out[3], const float m[16], const float p[3]);
/// f_83566170: the fit type 1 box function (light-space extents of the record's corners)
void shadow_box_light_extent(const CascadeFitRecord& r, float out[6], const float box[6]);
/// f_83566350: the plain box function (the box through the light's view-projection, clamped to [-1, 1])
void shadow_box_projected_extent(const CascadeFitRecord& r, float out[6], const float box[6]);

/// f_834a87f0 (x0 the segment's two points, x1 the plane, x2 &t or null)
int32_t segment_plane_intersect(const float seg[2][3], const float plane[4], float* t);
/// f_835673d0 (x0 out, x1 the segments' polygon, x2 in, x3 the plane)
void shadow_polygon_clip(ShadowBodyPolygon& out, ShadowBodyPolygon& cut, const ShadowBodyPolygon& in, const float plane[4]);
/// f_835679d0 (x0 the body: its +0xb0 is `epsilon`, x1 the polygon, x2 the point)
int32_t body_point_index(const ShadowBodyPolygon& poly, const float p[3], float epsilon);
/// f_83567910 (x0 the body: its segments, x1 the point)
int32_t body_segment_take(ShadowBodyPolygonList& segments, const float p[3], float epsilon);
/// f_835676d0 (x0 the body, x1 the list the cap goes into): true when the cap was built
bool body_cap_build(ShadowBody& body, ShadowBodyPolygonList& list, float epsilon);
/// f_835671e0 (x0 the body, x1 the plane); `epsilon` the body's +0xb0 (CascadeFitRecord::same_point_epsilon)
void shadow_body_clip_plane(ShadowBody& body, float epsilon, const float plane[4]);

}  // namespace hr::port::shadow
