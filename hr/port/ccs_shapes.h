// Verified against 0x800a0004 .. 0x800a1c60, 0x800a1de4 .. 0x800a1e9c, 0x800a2784 .. 0x800a27e8, 0x800a2a88 .. 0x800a2ba4, 0x800a2bac .. 0x800a2c1c, 0x800a2c48 .. 0x800a2c84, 0x800a2c94 .. 0x800a2cb0, 0x800a3498 .. 0x800a34c4, 0x800a34e4 .. 0x800a36f0, 0x800a3738 .. 0x800a37b0, 0x800a395c .. 0x800a398c by line on 2026-11-27: 2 deviations fixed, 1 listed
// (with hr/port/ccs_submesh_runs.cpp: the branch graph from 0x800a0004 to the join 0x800a1c60 reaches exactly these
// 2173 instructions, every block covered by the two files; work/re-scratch/p2/verify/ccs_shapes/reach.py)
//   - ccs_shapes_views: the default LOD test, the q78 list index, the parts / runs LOD and the slot-alloc arguments
//     read view / lod / c / o / cv / slot / local from the locals at x29-0xc0.. at each use (vfunc +0x50 gets their
//     address and may change them), not from the values set at the rebuild's start.
//   - ccs_shapes_views: the third record's pass word is always the virtual call (0x800a2aec): the default is taken
//     only when [[SI]+0x60] is 0x800a8780 itself, not when it equals g_84cb5d88.
//   Listed: with no view record (0x800a0010) the tail tests the x9 the entry left (each entry path loads it from
//   [sp+0xe8] = [model+0x50], 0x8009bc7c, except possibly via region F's 0x8009fffc fallthrough, U); the port takes
//   [model+0x50].
// cull_cpu_shapes 0x8009bb80, region E2: the per-view shape-list cache and its rebuild (the shape loop that sorts a
// model's shape items into the view's six queues). 0x800a0004..0x800a1c5c with its out-of-line blocks
// (0x800a1b90..0x800a1c34, 0x800a1de4..0x800a1ea4, 0x800a2784..0x800a2cb0, 0x800a3498..0x800a36ec), the tail
// 0x800a1c5c / 0x800a3738..0x800a37ac / 0x800a395c up to the join at 0x800a1c60. The submesh run builder
// (0x800a0880..) is hr/port/ccs_submesh_runs.cpp. docs/graphics/shadows.md "Recipe: the per-cascade CPU cull" and
// "Recipe: per-submesh selection" are the prose (one correction, C 0x800a05a0: a cascade whose f[ctx+0xd88+8k] >= 1.0
// is only added to the sphere test's skip mask; the test goes on with the others).
//
// Entry (C 0x8009fa10..0x8009fa74, not in this port): with h[[model+0x38]+0x2a] == 0 or [model+0x80] null the code
// goes to 0x800a0004 when w[model+0xc] != 0, else to 0x8009fa28 (which skips this region and its tail); otherwise
// region F runs first and reaches 0x800a0004 the same way. The caller of ccs_shapes_views decides that.
//
// For each view record VR (sp+0x188, 0x38 bytes each, while [VR+0] = V != 0; region A builds them):
//   D = [model+0x38], R = [D+0] + 0x78·h[V+0] (the view's cache).
//   Rebuild when b[R+0x74] bit 0, b[VR+0x1b] & 0x18, q[VR+0x10] != q[R+0x68] or w[VR+0x18] != w[R+0x70] (C 0x800a005c).
//   The rebuild (C 0x800a0200..0x800a0308, 0x800a1c34): the 6 queue counts = 0, then for each shape k < h[model+0x24]
//   the item SI = [[model+0x158] + 8·h[[model+0x30]+2k]] (or the vfunc +0x1f0) goes through the shape loop below; then
//   q[R+0x68] = q[VR+0x10], w[R+0x70] = w[VR+0x18], b[R+0x74] bit 0 cleared.
//   Then always (C 0x800a0088..0x800a01fc): for each queue k with n = h[R+0x10+0x10k] != 0: old = ldadd(n,
//   w[V+0x204+0x100k]); the n record pointers [R+8+0x10k] are copied to [V+0x1f8+0x100k] + 8·old.
//
// The shape loop (C 0x800a033c..0x800a0330): with mat = h[SI+0x1a]: skipped unless b[V+3] & b[[D+8]+0x14·mat+0x11];
// the variant e = [D+0x10] + 0xc·(b[D+0x20]·mat + h[V+0]) (32-bit madd); e4 = b[e+4].
//   1. The shadow mask w21 = b[e+5] & S (S from VR's word +0x10, see ccs_shapes.cpp). With b[VR+0x1b] bit 4 and w21
//      bit 5: the cascade test (cascade_box_test per part when the item has >= 2 parts and w[F+0x2b0] != 2, else the
//      sphere against each cascade's planes). w21 != 0: a shadow record (queue 4, w[D+0x18] |= 0x10).
//   2. (e4 & 5) == 0: next shape. Else b48 (drawn for the camera) and b44 (the slot-alloc argument): b[VR+0x1b]
//      bit 3 clear: b48 = 1; vfunc +0x50 not the default: b48 = hook; else the default LOD and sphere test, with the
//      submesh runs (hr/port/ccs_submesh_runs.cpp) for items with w[SI+0x54] & 3 == 3. b[SI+0x54] bit 3 (default
//      path only): cull_geometry_slot_alloc.
//   3. u146 = w[e+8] & w[VR+0x14]; drawn when w[VR+0x10] bit 3, or ((1 << b[D+0x22]) & w[VR+0x10]) != 0 and b48, or
//      u146 bit 30: the main record (e4 bit 0; queue (e4 & 8) == 0, w[D+0x18] |= 1 << that) and the second one
//      (queue 5) when e4 bit 3 and b[VR+0x1b] bit 5. Then, when drawn (else the next shape, 0x800a1898), the third
//      record when e4 bit 2 or b[VR+0x1b] bit 0 (queue 2 when e4 bit 3, else 3; w[D+0x18] |= 4 << ((e4 & 8) == 0)).
//
// Records (0x18 bytes, [R+0] + 0x18·cnt; cnt counts over the whole rebuild): +0 the sort key, +8 the mask word,
// +0xc h 0, +0xe the flags, +0x10 SI. The key's pass word w = vfunc +0x60 (SI, k) (default 0x800a8780:
// w[[SI+0x68] + 0x40k + 0x38]): k = 0 / 3 (e4 bit 4) main, 2 second, 8 shadow, 9 third (always the virtual call).
//
// Fields read (owner; C unless marked):
//   model (the scene model): +0x0 vtbl (+0x1f0 the item fetch), +0x24 h count, +0x30 the item indices (h), +0x38 D,
//     +0x48 the instance set, +0x50 X50, +0x158 the items                                        port (model setup)
//   D: +0 the view caches (0x78), +8 the materials (0x14: +0 w flags, +0x10 b, +0x11 b view mask), +0x10 the variants
//     (0xc: +4 b e4, +5 b cascades, +8 w mask), +0x18 w (written), +0x20 b variants per material, +0x22 b camera
//                                                                                                  port (model setup)
//   SI (the shape item): +0 vtbl (+0x30, +0x38, +0x40, +0x50, +0x60), +8 M2, +0x18 h the shape, +0x1a h mat, +0x1e h
//     flags (bits 2, 4..7 the LOD limit), +0x20 b, +0x22 h, +0x54 w flags (bits 0, 1, 3, 7), +0x68 the pass slots
//     (0x40 each; [+8] the FSHP for b+0x5b), +0x78 the per-view submesh lists (0x18), +0x80 the slot object   port
//   M2 (the item's model): +0x38 ([+8] the materials: +0x10 b), +0x60 the sphere pointer (== M2+0x68: none),
//     +0x100 the shape entries (0x70; +0x38 the world sphere, +0x40 the boxes, +0 the FSHP)        port / file
//   V (the view, 0x830 bytes, cull_view_setup 0x807cd670): +0 h index, +3 b mask, +0x18 + 8c the cameras (c < 28),
//     +0xf8 + 8c the cull volumes (c < 28; each = the camera + 0x290, 0x807cd6bc..0x807cda10),
//     +0x1f8 + 0x100k the lists (+0xc the counter), +0x818 the occluder                          game logic (U: writer)
//   C (the camera): +8 the 4 side planes (vec4), +0xa8..+0xd7 the view rows, +0x1c8 near, +0x1e4 the LOD scale  I
//   ctx: +0xd58, +0xd60, +0xd88 (hr/port/cascade_box_test.h), +0x3b70 the push list, +0x3b78 the slot context
//   VR: +0 V, +0x10 w u57 (bit 3: all cameras, bits 5..8 the cascades with b1b bit 6, bit 9 the cascade bit 4, the
//     camera bits), +0x14 w the mask filter, +0x18 w (+0x19 b11, +0x1a the LOD, +0x1b the flags), +0x20 f
//                                                                                                  region A
//
// The hand code (hr/model.cpp, hr/renderer.cpp, hr/shadows.cpp) differs:
//   - It picks passes from the material render infos (depth[k], prepass2), not the variant byte e4 with the pass
//     word vf60(k) (k = 0 / 3, 2, 8, 9), which the game puts in the sort key at bit 20.
//   - shadows.cpp cascade_sphere_in: unfused p0·c0 + p1·c1 + p2·c2 − p3 > r and a kMaxPlanes stop; the game uses
//     fma(pz, cz, fma(px, cx, cy·py)) − pw, r < d, and a plane j >= 24 reads plane 0. It drops a draw culled for a
//     cascade; the game only ORs the bits into the shadow record's mask (w21 & 0xdf). The multi-part box branch, the
//     class functions and the d88 skip are not ported there.
//   - It always draws whole LOD meshes: no submesh runs, no occluder-tested submeshes, no 6-byte lists.
#pragma once

#include <cstdint>

#include "port/cascade_box_test.h"
#include "port/ccs_submesh_runs.h"

namespace hr::port {

struct CcsShItem;
struct CcsShModel;

/// The code addresses the default vfuncs are compared with (globals, loaded; U: their values in this build)
struct CcsShGlobals {
    uint64_t g84ca3100 = 0;   // the model's +0x1f0 default
    uint64_t g84cb5d60 = 0;   // the item's +0x30 default (the part count)
    uint64_t g84cb5d80 = 0;   // +0x40 (the sphere)
    uint64_t g84cb5d88 = 0;   // +0x60 (the pass word, 0x800a8780)
    uint64_t g84cb5d90 = 0;   // +0x50 (the LOD test)
    uint64_t g84cb5928 = 0;   // the shadow's sphere class function
};

/// A record (0x18)
struct CcsShRecord {
    uint64_t q00 = 0;               // the sort key
    uint32_t w08 = 0;               // the mask word
    uint16_t h0c = 0;
    uint16_t h0e = 0;               // the flags
    const CcsShItem* q10 = nullptr;
};

/// A queue in R (R+8 + 0x10k)
struct CcsShQueue {
    CcsShRecord** q00 = nullptr;
    uint16_t h08 = 0;               // the count
};

/// R = [D+0] + 0x78·h[V+0]
struct CcsShViewCache {
    CcsShRecord* q00 = nullptr;     // the records (U: capacity)
    CcsShQueue queues[6];           // +0x08..+0x67
    uint64_t q68 = 0;
    uint32_t w70 = 0;
    uint8_t b74 = 0;
};

/// A material entry (0x14)
struct CcsShMat {
    uint32_t w00 = 0;   // bit 20 (b+2 bit 4): |= 0x400; bit 22 (b+2 bit 6): the third record's mask form; bit 25
                        // (b+3 bit 1): |= 0x800
    uint8_t b10 = 0;    // low 4 bits into the record flags
    uint8_t b11 = 0;    // the view mask
};

/// A variant (0xc)
struct CcsShVariant {
    uint8_t b04 = 0;
    uint8_t b05 = 0;
    uint32_t w08 = 0;
};

/// D = [model+0x38]
struct CcsShModel38 {
    CcsShViewCache* q00 = nullptr;
    const CcsShMat* q08 = nullptr;
    const CcsShVariant* q10 = nullptr;
    uint32_t w18 = 0;               // written: the queues used (zeroed by region A, 0x8009bbe4)
    uint8_t b20 = 0;                // the variants per material = the view-cache count ([D+0] has b20 entries)
    uint8_t b22 = 0;                // the camera
};

/// A view list (V+0x1f8 + 0x100k)
struct CcsShViewList {
    CcsShRecord** q1f8 = nullptr;
    int32_t w204 = 0;               // the counter (ldadd)
};

/// The camera C ([V+0x18 + 8c])
struct CcsShCamera {
    float f08[4][4] = {};           // the side planes (nx, ny, nz, w)
    float f0a8[3][4] = {};          // +0xa8: rows x (a8, ac, b0, b4), y (b8..c4), z (c8..d4)
    float f1c8 = 0;                 // near
    float f1e4 = 0;                 // the LOD scale
};

/// The view V
struct CcsShView {
    uint16_t h00 = 0;
    uint8_t b03 = 0;
    const CcsShCamera* q18[28] = {};    // +0x18 + 8c, c < 28 (cull_view_setup 0x807cd6bc..0x807cda10)
    const CullVolume* q0f8[28] = {};    // +0xf8 + 8c (= q18[c] + 0x290 in the engine)
    CcsShViewList lists[6];             // V+0x1f8 + 0x100k: q at +0, w counter at +0xc (stride 0x100 in the engine)
    const CcsOccluder* q818 = nullptr;
};

/// A view record VR (sp+0x188 + 0x38·i)
struct CcsShViewRecord {
    CcsShView* q00 = nullptr;
    uint32_t w10 = 0;
    uint32_t w14 = 0;
    uint32_t w18 = 0;               // the bytes +0x18..+0x1b
    float f20 = 0;
    uint8_t b19() const { return (uint8_t)(w18 >> 8); }
    uint8_t b1a() const { return (uint8_t)(w18 >> 16); }
    uint8_t b1b() const { return (uint8_t)(w18 >> 24); }
};

/// [SI+0x68]: the pass slots (0x40 each)
struct CcsShItemSlots {
    const CcsFshp* q08 = nullptr;   // the FSHP (b+0x5b)
    uint32_t w38[10] = {};          // w[+0x40k + 0x38]
};

/// [[M2+0x38]]
struct CcsShMatSet {
    const CcsShMat* q08 = nullptr;
};

/// M2 = [SI+8]
struct CcsShItemModel {
    const CcsShMatSet* q38 = nullptr;
    const float* q60 = nullptr;     // the sphere (x, y, z, r)
    bool q60_inline = true;         // q60 == M2+0x68: take the shape entry's
    const CcsShapeEntry* q100 = nullptr;
};

/// The item's vtable entries (code addresses)
struct CcsShItemVtbl {
    uint64_t q30 = 0, q38 = 0, q40 = 0, q50 = 0, q60 = 0;
};

/// A shape item SI
struct CcsShItem {
    const CcsShItemVtbl* q00 = nullptr;
    const CcsShItemModel* q08 = nullptr;
    uint16_t h18 = 0, h1a = 0, h1e = 0;
    uint8_t b20 = 0;
    uint16_t h22 = 0;
    uint32_t w54 = 0;
    const CcsShItemSlots* q68 = nullptr;
    CcsSubmeshList* q78 = nullptr;
    const void* q80 = nullptr;
};

/// The instance (the tail's [model+0x48]+0x10 entries)
struct CcsShInstance {
    uint16_t h86 = 0;
    const void* q90 = nullptr;      // pushed when bit 9 of h86 and h[q90+0x12] != 0
    uint16_t q90_h12 = 0;
};

struct CcsShInstanceSet {
    const CcsShInstance* const* q10 = nullptr;
    uint16_t h24 = 0;
};

/// The model
struct CcsShModel {
    uint64_t vt1f0 = 0;             // [[model]+0x1f0]
    uint16_t h24 = 0;
    const uint16_t* q30 = nullptr;
    CcsShModel38* q38 = nullptr;
    const CcsShInstanceSet* q48 = nullptr;
    const void* q50 = nullptr;      // X50
    uint16_t q50_h12 = 0;           // h[X50+0x12]
    CcsShItem* const* q158 = nullptr;
};

/// [ctx+0x3b70]
struct CcsShPushList {
    int32_t w08 = 0;                // ldadd
    int32_t w0c = 0;                // the capacity
    const void** q10 = nullptr;
};

/// The calc context's fields
struct CcsShCtx {
    CcsShadowSet shadows;           // ctx+0xae0..: +0xd58, +0xd60, +0xd88
    CcsShPushList* q3b70 = nullptr;
    const void* q3b78 = nullptr;    // the slot context
};

/// x29-0xc0..-0x68: the per-view locals; vfunc +0x50 gets &view (x29-0xc0)
struct CcsShViewLocals {
    uint32_t view = 0;              // -0xc0
    uint32_t cam = 0;               // -0xbc
    int32_t lod = 0;                // -0xb8
    const CcsShCamera* c = nullptr; // -0xb0
    const CcsOccluder* o = nullptr; // -0xa8
    const CullVolume* cv = nullptr; // -0xa0
    const void* slot = nullptr;     // -0x98
    float* local = nullptr;         // -0x90 = &f68
    float f68 = 0;                  // -0x68: f[VR+0x20] per item; the default LOD test writes (near − (zv + r))·C.1e4
};

/// HOOK [[model]+0x1f0] when not g_84ca3100: (model, idx) -> the item
CcsShItem* hook_ccs_item_fetch(uint64_t fn, const CcsShModel& model, uint16_t idx);
/// HOOK [[SI]+0x30] when not g_84cb5d60: (SI, lod) -> the part count of that LOD
int32_t hook_ccs_item_parts(const CcsShItem& si, int32_t lod);
/// HOOK [[SI]+0x38] (always virtual; default 0x83607670): (SI, 0, part, box) grows box (min xyz, max xyz) by the part
void hook_ccs_item_part_box(const CcsShItem& si, uint32_t a1, int32_t part, float box[6]);
/// HOOK [[SI]+0x40] when not g_84cb5d80: (SI, sph) -> the sphere (x, y, z, r)
void hook_ccs_item_sphere(const CcsShItem& si, float sph[4]);
/// HOOK [[SI]+0x50] when not g_84cb5d90: (SI, locals) -> b48
uint32_t hook_ccs_item_lod_test(const CcsShItem& si, CcsShViewLocals& locals);
/// HOOK [[SI]+0x60] when not g_84cb5d88: (SI, k) -> the pass word
uint32_t hook_ccs_item_pass_word(const CcsShItem& si, int32_t k);
/// HOOK the shadow's sphere class function when not g_84cb5928: (obj, sph, a5, skip) -> the cascade bits
uint32_t hook_ccs_shadow_sphere_fn(uint64_t fn, const CcsShadow& obj, const float sph[4], uint32_t a5, uint32_t skip);
/// HOOK cull_geometry_slot_alloc 0x8361fde0: ([ctx+0x3b78], [SI+0x80], view, lod, 1, b44)
void hook_ccs_slot_alloc(const void* slot, const void* obj, uint32_t view, int32_t lod, uint32_t one, uint32_t b44);

/// The default pass word (0x800a8780) or the hook
uint32_t ccs_item_pass_word(const CcsShItem& si, int32_t k, const CcsShGlobals& g);

/// The shape loop and the cache copy for each view record (0x800a0004..0x800a1c5c), then the tail push
/// (0x800a1c5c..0x800a1c60). vrs ends at the record with q00 null. a5 = cull_cpu_shapes' w5 ([sp+0x104])
void ccs_shapes_views(CcsShModel& model, const CcsShViewRecord* vrs, const CcsShCtx& ctx, const CcsShGlobals& g,
                      uint32_t a5);

}  // namespace hr::port
