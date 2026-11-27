// Verified against 0x8363c470 .. 0x8363c96c by line on 2026-11-27: 0 deviations fixed
//   (0x8363c95c..0x8363c96c, the P+0x24 |= t & 6 block past the named end, included; b.hi / b.pl taken on NaN,
//   b.gt / b.mi / fcsel gt not, as ported)
// The per-view instance cull: cull_instances_view(model, ctx, a2, a3, flags, arena), 0x8363c470..0x8363c95c
// (319 instructions). For each instance of the model's instance set: the record, the near test, the 4 side planes,
// the occluder, then the LOD (f_836b82e0) and the view's visible list. docs/graphics/shadows.md "Recipe: the per-view
// instance cull" is the prose.
//
// Callers: none by bl; one pointer, the cull function table 0x84c2f838 (entries 76..79, 108..111). The other entries
// are template instances of the same routine (f_83628cb0.. call f_836b82e0 at the same offsets) and are not ported.
//
// Arguments: x0 the model, x1 the cull context, x2 not read, x3 the read-back set, w4 the flags (bits 4, 5 read),
// w5 the arena slot.
//
// Fields read (offset, owner):
//   model+0x12 h (bit 2: the sphere hook), +0x17 b (the LOD count n with flag bit 5), +0x38 → b+0x22 (the camera
//   record index), +0x40 (the LOD tables, 0x100 bytes per view), +0x48 M, +0x88 the LOD owner S, +0x90 the sphere
//   object (vfuncs 0, 2)                                                                        port (the model)
//   M+0x10 the instances, h[M+0x24] the count, w[M+0x30] the view count, M+0x38 the visible list headers
//                                                                                               port (the instance set)
//   I+0x08 the records, I+0x28 the sphere, I+0x70 w, I+0x86 h (bits 0, 3, 6)                     port / game logic
//   ctx+0 V, ctx+0x08 → b+0x22 (the bit to clear), w[ctx+0x24] (the mask), b[ctx+0x2c] (the minimum LOD)
//   written: w[ctx+0x10], b[ctx+0x1b] bit 0, f[ctx+0x1c] (max z + r), f[ctx+0x28] (max screen size)
//                                                                                               game logic (the cull job)
//   h[V+0] the view index, f[V+8], V+0x18 + 8k the camera records, V+0x818 the occluder           game logic (cull_view_setup)
//   C+0x08..+0x47 the planes, C+0xa8..+0xd7 the view rows, f[C+0x1c8] near, f[C+0x1e0]           game logic (the camera)
//   f[O+0x6a0] and the occluder's fields (hr/port/cull_occluder.h)                               game logic (the occlusion read-back)
//   a3+0x130 w, a3+0x138 the read-back records (0x5548 bytes): h+0x54dc, b+0x54e1, the queues at +0x54e8 + 0x18k
//   (w+0 the capacity, q+8 the entries (16 bytes: b+0, q+8), w+0x10 the counter (ldadd))         game logic (U: the reader)
//   [[g_84cb5a10] + 0x18·arena + 0x10] the arena cursor                                          system
//   w[[[g_84ca6db8]]+0xc] bit 0 (f_835b2190)                                                     system (the frame parity, I)
//
// Callees: the sphere object's vfunc 2 / vfunc 0 (hooks), cull_occluder_sphere_test (ported), f_836b82e0 (ported),
// f_835b2190 and cull_visible_list_add (ported), f_81236090 (hook).
//
// Where the hand port in hr/renderer.cpp ("the main view's per-instance cull") differs from this code: it uses the
// occluder path's near test (near > r - z) and view x / y (the y product rounded) for every view; without an occluder
// the code tests near - r > -z and rounds the x product instead (C+0xb4 + fma(C+0xb0, z, fma(C+0xac, y, C+0xa8 · x))).
// Its plane max drops a NaN (fmaxv keeps it: culled) and its near test keeps an unordered compare (b.hi culls). No
// occluder test, no sphere hook ([model+0x90] vfunc 0 under h[model+0x12] bit 2). A culled instance there is dropped;
// here it loses only the bit b[[ctx+8]+0x22] (bits 0, 1 when 0) and keeps its other bits, LOD and list entry. The
// occluder's bits 1..2 into P+0x24, P+0x28 = b[ctx+0x2c], n = 1 without flag bit 5, C+0x1e0 (there 1 / tan(fovy / 2)
// with std::tan) and the context maxima, read-back queue and LOD nibble are not there.
#pragma once

#include <cstdint>

#include "port/cull_occluder.h"
#include "port/cull_types.h"
#include "port/cull_visible.h"

namespace hr::port {

/// M = [model+0x48], the instance set
struct InstanceSet {
    Instance* const* q10 = nullptr;    // h24 instances
    uint16_t h24 = 0;
    uint32_t w30 = 0;                  // the view count (a view at or past it uses list 0)
    VisibleList* q38 = nullptr;        // one header per view
};

/// [model+0x38]
struct CullModel38 {
    uint8_t b22 = 0;                   // the camera record index k (C = [V + 0x18 + 8k])
};

/// x0, the model
struct CullModel {
    uint16_t h12 = 0;                  // bit 2: the sphere object may move the sphere
    uint8_t b17 = 0;                   // the LOD count
    const CullModel38* q38 = nullptr;
    const uint8_t* q40 = nullptr;      // the LOD tables (0x100 bytes per view)
    InstanceSet* q48 = nullptr;
    const LodOwner* q88 = nullptr;
    const void* o90 = nullptr;         // &model+0x90, the sphere object (for the hooks)
};

/// [x1+0], the view
struct CullView {
    uint16_t h000 = 0;                 // the view index
    float f008 = 0;                    // P+0x30
    const CameraRecord* const* q018 = nullptr;   // the camera records V+0x18 + 8k, k < 28 (cull_view_setup 0x807cd6bc..)
    const Occluder* q818 = nullptr;              // read only with flags bit 4 (0x8363c4c8)
};

/// [x1+8]
struct CullCtx08 {
    uint8_t b22 = 0;                   // the mask bit a culled instance loses (0: bits 0 and 1)
};

/// x1, the cull context
struct CullContext {
    const CullView* q00 = nullptr;
    const CullCtx08* q08 = nullptr;
    uint32_t w10 = 0;                  // the instance's mask (written), and at the end the OR of the visible masks
    uint8_t b1b = 0;                   // bit 0: a visible instance had I+0x86 bit 3
    float f1c = 0;                     // max(z + r) over the tested instances
    uint32_t w24 = 0;                  // the full mask
    float f28 = 0;                     // max screen size over the tested instances
    uint8_t b2c = 0;                   // the minimum LOD
};

/// A read-back queue (a3 record + 0x54e8 + 0x18k)
struct ReadbackEntry {
    uint8_t b00 = 0;
    const Instance* q08 = nullptr;
};

struct ReadbackQueue {
    uint32_t w00 = 0;                  // the capacity
    ReadbackEntry* q08 = nullptr;
    uint32_t w10 = 0;                  // the counter (ldadd in the engine)
};

struct ReadbackRecord {
    uint16_t h54dc = 0;                // bits 9 and 10 both set: queue
    uint8_t b54e1 = 0;                 // the queue index
    ReadbackQueue* q54e8 = nullptr;    // the queues (0x18 bytes each in the engine)
};

/// x3
struct ReadbackSet {
    uint32_t w130 = 0;
    ReadbackRecord* q138 = nullptr;
};

/// The system values the cull reads (besides LodGlobals)
struct CullGlobals {
    VisibleEntry* arena_cursor = nullptr;   // [[g_84cb5a10] + 0x18·arena + 0x10]
    uint32_t frame_parity = 0;              // w[[[g_84ca6db8]]+0xc]
};

/// The sphere object's vfunc 0 argument record (sp+0xb0..+0xf7)
struct SphereHookArgs {
    uint32_t w00 = 2;
    const CullModel* q08 = nullptr;
    const Instance* q10 = nullptr;
    uint64_t q18 = 0;
    uint32_t w20 = 0;                  // the view index
    const CameraRecord* q28 = nullptr;
    float* q30 = nullptr;              // the sphere copy (x, y, z, r), the hook may change it
    uint64_t q38 = 0, q40 = 0;
};

/// HOOK (virtual, [[model+0x90]+0x10] called with model+0x90): non-zero lets vfunc 0 move the spheres
uint32_t hook_cull_sphere_gate(const void* o90);

/// HOOK (virtual, [[model+0x90]+0] called with model+0x90 and the record): may rewrite the sphere copy
void hook_cull_sphere_adjust(const void* o90, SphereHookArgs& args);

/// HOOK f_81236090 0x81236090 (45 instructions, 127 callers): commits the list's w00 · 0x28 bytes of the arena slot
/// (the cursor advances and is 64-byte aligned) and updates the slot's per-core low-water mark; no draw-set effect
void hook_cull_arena_commit(const VisibleList& list, int32_t arena);

/// cull_instances_view: true when some instance stayed visible (ctx.w10 the OR of their masks)
bool cull_instances_view(const CullModel& model, CullContext& ctx, ReadbackSet* readback, uint32_t flags,
                         int32_t arena, const LodGlobals& lg, const CullGlobals& cg);

}  // namespace hr::port
