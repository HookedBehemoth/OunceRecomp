// INCOMPLETE: the check fails since f_8035e600 (env_cube_unit_request) was ported in: seed 1, 961 of 3000 differ,
// all in the hook event log: the port logs one more pool lock/unlock event than the engine, at pool +0x848 where the
// engine's is at +0xea8 (host_s1.log: "events memory ... #n kind 1/1: [1] 848/ea8"). Left out of meson.build until fixed.
// Before that change the check passed: seed 1, 3000 cases, 0 differ.
// UNVERIFIED by line. env_cube_frame_setup 0x8035d6a0 (673 instructions, whole; one caller, f_8035c940 <- job_calc_runner).
// Test: hr/port/tests/env_cube_frame_setup (engine vs port under emulation, bitwise).
//
// With it, f_8035e600 (107 instructions, whole; its one caller; named env_cube_unit_request): the writer of the entry's
// eye +0x178 and near / far +0x184 / +0x188 that pass_env_cube_camera 0x8025e740 reads.
//
// Translation unit: 0x8035d6a0..0x8035e7ac with its single-caller callees f_8035e140, f_8035e600 and f_8035e920 next to
// it (f_8035e140 and f_8035e920 not ported: hooks). Likely original unit (I): the agl-like cube map manager's per-frame calc.
//
// Per frame, for the cube manager M (= [scene+0x30f0]):
//  1. Resets the two key jobs' counters (+0x58 / +0x60 / +0x74 / +0x88, +0x158 / ...), clears M+8 bit 2.
//  2. For each entry E (M+0xef0, count M+0xee8, signed): without a unit (E+0x160 == 0) and M+0xa98 (the pool's request
//     count) != 0: env_cube_unit_request (M+0x848, E, 0, -1, i) (below), then E+0x198 = 0, E+0x1b8 / +0x1b9 = 0, E+0x1b0 = M+0xef8. With a
//     unit (before or after that): E+0x1b9 = min(E+0x1b8 + min(b M+0xb, w M+0x268 - given), 7) (signed compares), the
//     faces given += (that == E+0x1b8) ? 0 : min(E+0x1b8 + ..., 6) - E+0x1b8, M+8 |= 4. Then E+0x19c > 0 (signed):
//     f_8353fd00(E) (a hook; the SH update, docs/graphics/injection.md row 13).
//  3. M+0xc = the faces given (a byte). If its low byte is 0, go to 6.
//  4. ubo_model_scene_view_write(M+0x258); unless b M+0x262 bit 1: slot k < 44: when q M+0x1148+8k != 0, it goes into
//     M+0x278+8k and b M+0x3e0+0x10k bit 0 is cleared. system_texture_table_write(M+0x258, 0).
//  5. For each entry with a unit U, in order (the camera index c counts on across entries):
//     P1 (U's near +0x2a0 / far +0x2c0, fovy pi/2, aspect 1) and P2 (near M+0x10 when > 0 else U's, far M+0x14 when
//     > 0 else U's), both sead perspective projections (vtable [g_84cb4ce0]+0x10, dirty, depth mode 2, depth swap
//     M+0xcb8 bit 17, device rotation / z scale / z offset from the globals); a frustum F at its defaults (identity
//     matrices, near 1, far 1000, fovy pi/4, aspect 16/9, empty box); f_8035e920(F, P1) (a hook: F's projection).
//     Then for each face f in [E+0x1b8, min(E+0x1b9, 6)) (signed; empty when begin >= end):
//       - the view matrix from the face table g_84ea18c0 (9 floats a face, rows r0..r2) and U's eye e:
//         row i = (r_i, -(r_i.z * e.z) - (r_i.y * e.y + r_i.x * e.x)) (fmul, fmadd, fnmadd); into the face camera
//         (+8 and +0x38) and F+0xa8; mtx34_inverse(F+0xd8, the view) (math/mtx34_inverse.h, called directly); F+0x108
//         the view as 4x4 transposed; f_8035e140(F) (a hook: F's world planes and box);
//       - the target T = [[E+0x150]+0x10]: x0, y0, x1, y1 = T+0x3c8.. (x1, y1 doubled by fadd when M+0xcb8 bit 0);
//       - f_80365cf0(M+0x12b0 record (c < M+0x12a8 ? c : 0), F) (a hook: the GPU cull record);
//       - view_camera_set(M+0x258, c, the view, P2, the view, [g_84ca23c0]) (a hook here; hr maps it onto
//         view/camera_volume.h's port);
//       - the view V (c < M+0x268 ? c : 0): its c3 block's alignment slot [[V+0x3e0]+0x28] called (twice) when not
//         the default (each time re-read); m2 of the current copy (loaded before those calls) = (x1 - x0, y1 - y0,
//         1 / w or 0 when w <= 0 (NaN: 0), the same for h) twice;
//       - ubo_view_pool_write(M+0x258, c, M+0x270 + 0x480 c (unbounded), sead_persp_proj_inline_a(P1), F, 1, 0)
//         (hooks);
//       - face records 2c and 2c + 1 (bounded by M+0x248: index 0 past it): the rectangle, its word copy, the rotation
//         word, 0, 1.0, the target's eight surface bytes (+0xc0, 0 for none; T re-read per record), 0x5c;
//       - c += 1.
//  6. M+0x18 = 0; M+0xf18 = (int8) M+0xc; M+0xf20 + 8k = M+0x270 views + 0x480 k + 0x60 for k < that; M+0x1120 =
//     &M+0x18, M+0x1130 = &M+0x48, M+0xf1c = b M+0xa, M+0x1138 = &M+0x148, M+0x1128 = &M+0x30.
//
// So the face draw's near / far (entry +0x184 / +0x188, STOPGAP(cube-near-far)) are the unit's +0x2a0 / +0x2c0 and
// its eye (+0x178, STOPGAP(cube-eye)) the unit's +0x278, copied at the request when the unit's +0x29c0 == +0x29c8;
// the unit's eye is env_cube_unit_position's (from the probe cube copy's +0x20) or the pool's +0x450. The writers of
// the units' +0x2a0 / +0x2c0 and of the copy's +0x20 are not read here (U).
//
// Inputs. Game state (hr takes it from captures): the manager's fields above, the entries, units (eye, near, far: the
// eye is env_cube_unit_position's, env/cube_unit_position.h), targets, views (block slots, member tables, copy
// addresses), records. Engine constants (from the image or a capture): the globals in EnvCubeFrameConstants and the
// face table g_84ea18c0 (pass_env_cube_face_table's static init: computed by hr/scene_inputs.h's table). Computed
// here: everything written.
//
// env_cube_unit_request (pool, E, face, i), under the pool's mutex (hooks): when the request count +0x250 >= 1 (signed),
// pops the request list's first node ([pool+0x248], the sentinel's next; unlinked, its +0 / +8 zeroed, the count - 1);
// none, or a unit U = node - (int32) pool+0x254 of 0: nothing more. Else: when U+0x29c8 == 0 it becomes U+0x29c0, and
// when the two are then equal and U+0x2d78 bit 2: U's eye = the pool's +0x450 (word copies); U+0x29d0..+0x29d8 = the
// pool's +0x444..+0x44c; E+0x150 / +0x158 = the pool's two 0x420-byte target arrays at i (0 past their counts,
// unsigned); E+0x1a8 = the pool, +0x160 = U, +0x18c = face (-1: E+0x18c), +0x190 = -1, +0x1a0 = 0, +0x19c = 0, +0x168 =
// the pool's +0x440, +0x130 = 0, +0x138 = +0x13c = (float) max(h[[U+0x10]+0x40], 1) (ucvtf); U+0x2d70 = E; when
// [E+0x160]'s +0x29c0 == +0x29c8: E's eye / near / far = U's +0x278 / +0x2a0 / +0x2c0 (word copies), and that unit's
// +0x2d78 bit 0 cleared.
//
// Not checked here (hooks, see their comments): f_8353fd00, ubo_model_scene_view_write,
// system_texture_table_write, f_8035e920 (647 instructions: F from P1), f_8035e140 (297: F's world planes and box),
// f_80365cf0 (131), view_camera_set (ported: view/camera_volume.h), sead_persp_proj_inline_a, ubo_view_pool_write (its
// m3 copy ported: view/view_pool.h), the block alignment slot. The negative-begin case (E+0x1b8 < 0: the face table
// index is an unsigned multiply in the engine, umaddl, an address far outside the table) is not reached by the test.
#pragma once

#include <cstdint>

#include "port/cull/occluder_build.h"
#include "port/env/cube_types.h"
#include "port/view/frustum.h"

namespace hr::port::env {

using Frustum = cull::grid::Frustum;
using view::SeadProjection;

/// The face camera on the stack (sp+0x50; 0x68 bytes): vtable &g_84c18b20+0x10, the view at +8 (view_camera_set's
/// x2 / x4) and a copy at +0x38
struct EnvCubeFaceCamera {
    uint64_t vtable = 0;
    float view[3][4] = {};          // +0x08
    float source[3][4] = {};        // +0x38
};
static_assert(sizeof(EnvCubeFaceCamera) == 0x68);

/// The engine constants and globals the function reads (values at the call; the port reads each once a use)
struct EnvCubeFrameConstants {
    uint64_t projection_vtable = 0;   // [g_84cb4ce0] + 0x10 (0x84c18c70)
    uint64_t frustum_vtable = 0;      // &g_84b4a8e8 + 0x10 (0x84b4a8f8)
    uint64_t camera_vtable = 0;       // &g_84c18b20 + 0x10 (0x84c18b30)
    uint32_t rotation = 0;            // w[[g_84cb4c38]] (w 0x84e9f6b8): P's device rotation and the records' +0xa0
    float z_scale = 0;                // f[g_84d61fcc] (1.0 in the image)
    float z_offset = 0;               // f[g_84e9f6bc]
    uint32_t depth_mode = 0;          // w[[g_84ca5858]] (w 0x84e9f6c0): F+0x269's byte
    uint32_t plane_init[3] = {};      // [g_84c9e7d8] (12 bytes at 0x83f05210): F's plane normals' defaults
    uint32_t identity34[12] = {};     // [g_84c9dee0] (0x83f04fc4): F+0xa8 / +0xd8
    uint32_t identity44[16] = {};     // [g_84ca7930] (0x83f1ba58): F+0x108 / +0x148 / +0x188
    const uint64_t* unk_470_source = nullptr;   // [g_84ca23c0] (0x83f0e464): view_camera_set's x5
    uint64_t alignment_default = 0;   // [g_84cb56e0] (0x8002a580, ubo_alignment_get)
    const float (*face_table)[9] = nullptr;     // g_84ea18c0: 6 faces of 9 floats (0x24 bytes)
};

// ---- hooks (the integration defines them) -------------------------------------------------------------------------

/// f_8353fd00 (E): 8 instructions, the SH chain of injection.md row 13
void env_cube_entry_sh_update(EnvCubeEntry& entry);
/// ubo_model_scene_view_write 0x80364ee0 (M+0x258)
void env_cube_scene_view_write(EnvCubeViewArray& views);
/// system_texture_table_write 0x80667d20 (M+0x258, 0)
void env_cube_system_texture_table_write(EnvCubeViewArray& views, uint32_t a1);
/// f_8035e920 (F, P1): F's projection part from P1 (647 instructions; I: the code of frustum_from_projection with P's
/// virtuals)
void env_cube_frustum_projection(Frustum& f, SeadProjection& p1);
/// f_8035e140 (F): F's world planes and box (297 instructions)
void env_cube_frustum_world(Frustum& f);
/// f_80365cf0 (record, F): the face's GPU cull record (M+0x12b0 + 0x600 i)
void env_cube_gpu_record_set(uint8_t* record, Frustum& f);
/// view_camera_set 0x8035a410 (M+0x258, c, view, P2, view, [g_84ca23c0]) (view/camera_volume.h's port over the views)
void env_cube_view_camera_set(EnvCubeViewArray& views, uint32_t index, const float view[3][4], SeadProjection& p2,
                              const float frustum_camera[3][4], const uint64_t* unk_470_source);
/// The block alignment slot [[V+0x3e0]+0x28] (x0 V+0x3e0), result unused
void env_cube_block_alignment(uint64_t fn, EnvCubeViewBlock& block);
/// sead_persp_proj_inline_a 0x8025b910 (P1): its matrix (the returned pointer is ubo_view_pool_write's x3)
const void* env_cube_projection_matrix(SeadProjection& p1);
/// ubo_view_pool_write 0x80354ac0 (M+0x258, c, view, matrix, F, 1, 0)
void env_cube_view_pool_write(EnvCubeViewArray& views, uint32_t index, EnvCubeView* view, const void* matrix,
                              Frustum& f, uint32_t a5, uint32_t a6);

// ---- the ports ----------------------------------------------------------------------------------------------------

/// f_8035e600 (x0 the pool M+0x848, x1 E, w2 (not read), w3 the face (-1: E+0x18c kept), w4 the index)
void env_cube_unit_request(EnvCubeUnitPool& pool, EnvCubeEntry& entry, int32_t face, uint32_t index);

/// env_cube_frame_setup 0x8035d6a0 (M)
void env_cube_frame_setup(EnvCubeManager& m, const EnvCubeFrameConstants& k);

}  // namespace hr::port::env
