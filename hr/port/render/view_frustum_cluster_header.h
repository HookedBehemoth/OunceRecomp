// Verified against f_800759b0 0x800759b0..0x80075bf8 by line on 2026-11-27 (tests/view_frustum_cluster_header: the
// function under emulation against the port, bitwise), and ubo_view_small_block_write 0x80075d40's UBO assembly
// (0x80075ea0..0x80075f10, 0x80075f14..0x80076040) by line.
//
// The light cluster header: f_800759b0 (obj, any) writes the 0x90-byte header at obj+0x390 and the slice count obj+0x18
// from the cluster object's CPU state; ubo_view_small_block_write (obj) (from job_phase_per_list 0x800766e0 for the views'
// objects (view + 0x3160), scene_env_procedural_update for the env cubes') then copies it into the
// AglViewFrustumClusterUBO block (+0x430, the uniform view_frustum_cluster_dispatch binds): member 0 = obj+0x390
// (0x90 bytes), member 1 = obj+0x118 (0x30: cViewMatrix), member 2 = the per-type light counters as (types + 3) / 4
// vec4s (the members' layout: f_80c5ea90's ubo_object_init(+0x430, 3) at 0x80c5ebc8 and the member records
// 0x80c5ebcc..0x80c5ed30: 0x24 words at +0, 3 vec4 at +0x90 (type 8), 4 vec4 at +0xc0 (type 0xa); both later types
// map to 4 in the copy's table 0x83f49262 / 0x83f49263 (+4 type), so both copies are memcpy, not f_8353e530).
// ubo_view_camera_write 0x806dc520 also copies obj+0x390 (0x90) into the view's gsys_context m21 (0x806dcf00..
// 0x806dcf18).
//
// f_800759b0 in order (C): header word h(o) = obj + o for o in 0x390..0x3ef:
//   h(0x3c8) = near (+0x238); h(0x39c) = types · 2 (b +0x24, lsl); h(0x3e4) = near' = +0x34 > near ? +0x34 : near
//   (fcmp, fcsel gt: a NaN compare takes near); h(0x3e0) = far (+0x23c); h(0x3e8) = far' = +0x38 < far ? +0x38 : far
//   (mi). Unless flags (w +0) bit 4: near' = +0x34 > dmin ? +0x34 : dmin and far' = +0x38 < dmax ? +0x38 : dmax with
//   dmin = (float)u32 +0x44 / 1000, dmax = (float)u32 +0x48 / 1000 (ucvtf, fdiv; s0 / s1 still +0x34 / +0x38:
//   0x80075a28..0x80075a3c), stored again. h(0x3ec) = +0x3c.
//   Without (any & 1) and flags bit 1 (0x80075a48, 0x80075a4c): X = Y = 1 (h(0x3a4), h(0x390)), h(0x3b4) = 1.0,
//   h(0x3bc) = h(0x3c0) = 0, h(0x3c4) = 1.0, Z = 1 (+0x18) (0x80075bb8..0x80075bd8).
//   Else (0x80075a50..0x80075b34): X = w +0x10, Y = w +0x14 (h(0x3a4), h(0x390)); r = 1 / (float)Y (h(0x3b4));
//   h(0x3bc) = 1 / logf(fma(2t, r, 1)) with t = +0x24c (2t = t + t); h(0x3c0) = -1 / near'; h(0x3c4) = 2t / (float)Y + 1
//   (fdiv then fadd: not the fma); s = logf(-(far' · h(0x3c0))) · h(0x3bc) (fnmul); Z by s: |s| not finite (the bits'
//   compare with 0x7f800000): Z = maxZ < 1 ? maxZ : 1 (maxZ = w +0xc; csinc lt); |s| > 2^31: Z = 1; else z = fcvtzs(s)
//   and Z = z < 0 ? 1 : (z + 1 >= maxZ ? maxZ : z + 1) (signed, 32-bit); +0x18 = Z. Unless flags bit 4 (the byte
//   re-read at 0x80075b00): Z = Z + 1 >= maxZ ? maxZ : Z + 1, +0x18 = Z, h(0x3e0) = near' · powf(h(0x3c4), (float)Z).
//   Then (0x80075b38..0x80075ba8): h(0x3a8) = Z, h(0x398) = 0, h(0x394) = Y · X, h(0x3d8) = X · Y · Z, h(0x3ac) = types,
//   h(0x3b8) = 1 / (float)Z, h(0x3a0) = X · Y · Z · types · 2, h(0x3d0) = 1 / +0x1b8, h(0x3d4) = 1 / +0x1cc,
//   h(0x3b0) = 1 / (float)X, h(0x3dc) = w +0x28 (X, Y as stored in h: 1 on the gated path). h(0x3cc) and
//   h(0x3f0..0x41f) are not written (their values: U).
// The UBO's member 0 field names (the sharcb's, docs/graphics/lights.md): mSizeY, mSizeXY, mListHead, mListDataSize,
// mElementHead, mSizeX, mSizeZ, mListTypeMax, then the reciprocals.
#pragma once

#include <cstdint>

namespace hr::port::render {

/// The cluster object's fields f_800759b0 reads (offsets in the object at view + 0x3160)
struct ClusterHeaderInput {
    uint32_t flags = 0;            // +0x000: bit 1 the grid on, bit 4 no depth fit / no extra slice
    int32_t max_z = 0;             // +0x00c
    int32_t size_x = 0, size_y = 0;// +0x010, +0x014
    uint8_t types = 0;             // +0x024: light list types
    uint32_t word_28 = 0;          // +0x028
    float near_limit = 0, far_limit = 0;   // +0x034, +0x038
    uint32_t word_3c = 0;          // +0x03c
    uint32_t depth_min = 0, depth_max = 0; // +0x044, +0x048: the lights' depth range · 1000 (the gather's)
    float proj_1b8 = 0, proj_1cc = 0;      // +0x1b8, +0x1cc (frame begin copies them from the frustum record)
    float near = 0, far = 0;               // +0x238, +0x23c
    float t = 0;                           // +0x24c
};

constexpr uint32_t kClusterHeaderWords = 0x24;   // obj+0x390..0x41f

/// f_800759b0 (obj, any): writes header[(o - 0x390) / 4] for the words it writes (header comes in with the object's
/// words: h(0x3cc) and 0x3f0.. pass through) and returns Z (+0x18)
int32_t view_frustum_cluster_header(const ClusterHeaderInput& in, bool any, uint32_t header[kClusterHeaderWords]);

/// ubo_view_small_block_write's counters (0x80075ea0..0x80075f08): counter k (k < count = w +0x5d8, ldrsw) into lane k
/// (k >= 16: lane 0); returns any counter != 0 (f_800759b0's w1). Lanes past the counters are the engine's
/// uninitialised stack: hr's zeros (lanes comes in zeroed)
bool view_frustum_cluster_counters(const uint32_t* counters, int32_t count, uint32_t lanes[16]);

/// The UBO's 0x100 bytes (ubo_view_small_block_write 0x80075f14..0x80076040): +0 the header (0x90), +0x90 obj+0x118
/// (0x30), +0xc0 the lanes, (b +0x24 + 3) >> 2 vec4s (at most the 4 the member holds)
void view_frustum_cluster_ubo(const uint32_t header[kClusterHeaderWords], const uint8_t view_118[0x30],
                              const uint32_t lanes[16], uint8_t types, uint8_t out[0x100]);

}  // namespace hr::port::render
