// Verified against 0x8009bb80 .. 0x8009bdd8, 0x8009c1e8 .. 0x8009c354, 0x8009c510 .. 0x8009da08 by line on 2026-11-27: 1 deviation fixed, 1 listed
//   Fixed: instance_slot_copy: the element base [B+0x18] and size [B+0x40] are read before the two vfunc +0x28 calls
//   (0x8009cd68..0x8009cda0, 0x8009cdd0..0x8009ce0c); the port read them after (and in unspecified order).
//   Listed: hook_anim_param_fn: the code also has s3 = P+0x0c (= s8) live at the blr (0x8009c580 / 0x8009c624 /
//   0x8009d86c); the hook does not pass it (U: whether the function reads s3; not changed, the signature is wired).
//   Reachability (traced statically from 0x8009bb80, conditional and unconditional branches, calls as fall-through,
//   stopping at 0x8009bd3c): the blocks reached are exactly 0x8009bb80..0x8009bd3c, 0x8009c1e8..0x8009c354 and
//   0x8009c510..0x8009da08, all ported here; 0x8009c354..0x8009c510 is not reached from the entry (dispatch code).
//
// cull_cpu_shapes 0x8009bb80, region A: everything the function does before the dispatch (docs: work/re-scratch/p2/
// brief_ccs.md). Address ranges (C, from work/re-scratch/p2/ccs.s):
//   0x8009bb80..0x8009bc84  the entry: model+0x16 bit 0, the event (0x8009cb50..0x8009cba8), the pass bits
//                           (0x8009ca58..0x8009cab0), F and w27, the +0x14 counter, vfunc +0x2a0 (the inlined default
//                           0x8009c510..0x8009c660 and 0x8009d838..0x8009d8b8, or its call 0x8009c660..0x8009c684)
//   0x8009c1e8..0x8009c334  the shape spheres (vfunc +0x2e8, the inlined default model_shape_spheres_update 0x835b97a0;
//                           with 0x8009cab0..0x8009caf0, 0x8009d528..0x8009d650, 0x8009d65c..0x8009d66c,
//                           0x8009d674..0x8009d680, 0x8009d8b8..0x8009d928)
//   0x8009c334..0x8009c354  the instance set X = [model+0x48] (with 0x8009c684..0x8009ca58, 0x8009caf0..0x8009cb50,
//                           0x8009cba8..0x8009d528, 0x8009d66c..0x8009d674, 0x8009d680..0x8009d838,
//                           0x8009d928..0x8009da08)
//   0x8009d650..0x8009d658  h[[model+0x50]+0x12] = 0
//   0x8009bc84..0x8009bd3c  the stack view records (11 records of 0xa8 bytes at sp+0x188)
//   0x8009bd3c..0x8009bdd8  the dispatch flags (sp+0x180..+0x185) and the index (returned). 0x8009bdd8.. (the table
//                           load, the three inlined entries, the call at 0x8009c108) belong to the dispatch region.
//
// Callers of cull_cpu_shapes: the cull job's model walk (U: not traced here).
//
// Arguments: x0 the model, w1 the flags, x2 the views (0x830 bytes each), w3 the view count, x4 the calc context, w5
// (passed on, [sp+0x104]).
//
// Fields read (offset, owner) — "game" = game logic (a capture), "file" = a file's value, "port" = another port:
//   model+0x00 vtable: slots +0x1f0, +0x2a0, +0x2e8 (and, for M = [X+8], slots +0x00, +0x68)          game
//   model+0x08 w (& ctx+0x3b2c: w27), +0x10 h (& w1: F), +0x12 h (bit 0 event, bit 8 set by the animation step and
//   cleared by the instance set, bit 9 the spheres), +0x14 h (bits 0..1 a counter modulo bits 2..3; bits 7..9 written),
//   +0x16 b (bit 0 cleared), +0x24 h (the shape list count), +0x30 (the shape list, h), +0x38 R, +0x48 X, +0x50 Y,
//   +0x60 (the sphere pointer), +0x68..+0x74 (the sphere when +0x60 points there), +0x90..+0xa8 the event sink (vtable
//   +0x00 invoke, +0x10 has-listeners; +0x98 / +0xa0 / +0xa8 a member-function pointer: object, function or vtable
//   offset, adjustment << 1 | virtual), +0xd8 (passed to the animation items), +0xf8 the matrix buffer, +0x100 the shape
//   entries (0x70 each), +0x118 the sphere accumulator (0x20 bytes), +0x158 the shape defs, +0x168 the animation
//   controller A, +0x2d0 / +0x2d4 / +0x2d8 the offset, h+0x2fc (bit 8: add the offset; bit 7 of the cast M: w3 of
//   model_world_matrix_set_full)                                                                           game
//   R: +0x00 (entries 0x78 bytes, b+0x74 bit 0 set), w+0x18 (zeroed), b+0x20 (the entry count), b+0x21 bit 0 (rebuild),
//   w+0x2c bit 5 (dispatch)                                                                                game / port
//   shape def [model+0x158][k]: h+0x18 (the entry index), w+0x54 (& 0x41: boxes)                           file
//   shape entry, shape resource, matrix buffer: hr/port/shape_sphere_world_update.h                        file / game
//   A: +0x08 (the owner model), w+0x10 / +0x18, w+0x20 / +0x28, w+0x30 / +0x38 (three item lists), f+0x40, b+0x44
//   (bit 1 / 2 / 3 skip a list, bit 4 enable); item T: vtable +0x18, +0x38, +0x08 P (f+0x00..+0x0c, +0x10 the function,
//   +0x18 its argument)                                                                                    game
//   X: +0x08 M, +0x10 the instances, h+0x22 the count, h+0x24 / +0x26 / +0x28, f+0x40..+0x68 (3 rows of 4), b+0x70
//   (bit 0 rebuild all, bit 4, bit 5 done), f+0x74..+0x88 the AABB, f+0x8c..+0x98 its sphere (both written)  game / here
//   I: +0x10 B, +0x28 the world sphere (read), q+0x78 the dirty mask (18 bits a slot), h+0x84, h+0x86 (bit 1 rebuild,
//   bit 2 event, bit 4 the slot copy, bit 6 live, bit 7 the member writes), h+0x88 (bits 0..1 the slot, 2..3 the slot
//   count)                                                                                                 game
//   B (the instance buffer): vtable +0x28 (the alignment), +0x18 (the CPU mapping), +0x20 (the pool offset), +0x30 (the
//   pool), w+0x40 (the element size), h+0x48, b+0x4a                                                      game (system)
//   the member layout [[[g_84cb5a08]+0xa0]]: w+0x04 + 0xc·m (m < 10), w+0xac (members 10..17: + 0x10·(m - 10))  system
//   ctx+0x3b2c w, ctx+0x3b40 f                                                                             game
//   b[views+2] bit 0                                                                                       game
//   g_84ca3148, g_84ca3158, g_84ca3100, g_84ca3010, g_84cb5d20, g_84cd98e8, g_84cd98e0 (the default functions the code
//   compares slots with), the guard g_84ca3058 and its static g_84ca3050 = g_84ca3060 + 0x10, g_84c9dee0, g_84c9ddc0
//   (arguments), [g_84cad820] / [g_84cadbd0] (NVN memory pool procs, I: GetFlags / FlushMappedRange)       system
//
// Callees: shape_sphere_world_update, shape_sphere_merge (f_800a8000), submesh_boxes_world_update (ported); libc_memmove
// (std::memmove); everything else hook_* below.
//
// Where hr/ (read only) computes the same things differently:
// - The model sphere [model+0x60]: hr/model.cpp model_sphere / GpuModel::placed_sphere take every shape of the model in
//   index order; the code walks the shape list [model+0x30] (h[model+0x24] entries) through vfunc +0x1f0 (inline:
//   [model+0x158][h]) and the def's h+0x18, plus the shapes linked from [[res+0x48]+0x640] (0x8009d528), and adds the
//   offset +0x2d0..+0x2d8 (model+0x2fc bit 8) to each record and box; the record's radius goes to +0xc from the
//   accumulator's +0x10. placed_sphere puts the placement into the bone matrices (the code uses the matrix buffer as it
//   is); hr skips a shape without spheres (the code assumes [entry+0x38] is set). The update runs only with
//   model+0x12 bit 9 and [model+0x60] == model+0x68, and clears bit 9.
// - Instance::sphere (hrhost/mirror_draw.cpp: instance_world_sphere of GpuModel::sphere): the code's writer is
//   model_world_matrix_set_full (hook here), called only when I+0x86 bit 1 or X+0x70 bit 0 (set when M+0x12 & 0x180,
//   with the rows X+0x40.. scaled by M's vfunc +0x68 first); otherwise I's sphere is the earlier frame's.
//   docs/graphics/shadows.md "Recipe: instanced models" says h[X+0x24] is the number of instances seen: it is the index
//   + 1 of the last live instance (0x8009c8c0, 0x8009c9bc); the count is h[X+0x28].
// - X's AABB X+0x74..+0x88 and its sphere X+0x8c..+0x98 (read by cull_instances_view step 1 and the render-view
//   tests) have no hr/ counterpart; hr/renderer.cpp's per-instance cull does not do step 1.
#pragma once

#include <cstdint>

#include "port/shape_sphere_world_update.h"
#include "port/submesh_boxes_world_update.h"

namespace hr::port::ccs {

struct Model;
struct InstanceSet;

/// The event record the code builds at sp+0x188 (0x8009cb74.., 0x8009c684..) and passes to the event sink
struct EventRecord {
    uint32_t w00 = 0;          // 0: the model's event, 1: an instance's
    const void* q08 = nullptr; // the model (event 0) or M = [X+8] (event 1)
    const void* q10 = nullptr; // 0, or the instance I (0x8009c924)
    uint64_t q18 = 0;
    int32_t w20 = -1;
    uint32_t w24 = 0;          // U: not written (the frame's earlier contents)
    uint64_t q28 = 0, q30 = 0, q38 = 0, q40 = 0;
};

struct ModelVtbl {
    uint64_t vf000 = 0;        // the cast (M only): == g_84ca3010 inline
    uint64_t vf068 = 0;        // the instance set's scale (M only)
    uint64_t vf1f0 = 0;        // the shape def of a list entry: == g_84ca3100 inline
    uint64_t vf2a0 = 0;        // the animation step: == g_84ca3148 inline
    uint64_t vf2e8 = 0;        // the shape spheres: == g_84ca3158 inline (model_shape_spheres_update 0x835b97a0)
};

struct EventSinkVtbl {
    uint64_t vf00 = 0;         // invoke(sink, rec): == g_84cd98e8 inline
    uint64_t vf10 = 0;         // has listeners(sink): == g_84cb5d20 inline (1)
};

/// [model+0x38]
struct PassBits {
    uint8_t* q00 = nullptr;    // entries of 0x78 bytes; b+0x74 bit 0 set for each
    uint32_t w18 = 0;
    uint8_t b20 = 0;
    uint8_t b21 = 0;
    uint32_t w2c = 0;
};

/// [model+0x158][k]: the shape item SI (hr/port/ccs_shapes.h CcsShItem is the same object)
struct ShapeDef {
    uint16_t h18 = 0;
    uint32_t w54 = 0;
};

struct AnimParam {
    float f00 = 0, f04 = 0, f08 = 0, f0c = 0;
    uint64_t q10 = 0;          // the function: s0 = fn(s0, s1, s2, x0 = q18)
    uint64_t q18 = 0;
};
struct AnimItemVtbl {
    uint64_t vf18 = 0, vf38 = 0;
};
struct AnimItem {
    const AnimItemVtbl* q00 = nullptr;
    AnimParam* q08 = nullptr;
};
/// [model+0x168]
struct AnimCtl {
    const Model* q08 = nullptr;
    int32_t w10 = 0;
    AnimItem* const* q18 = nullptr;
    int32_t w20 = 0;
    AnimItem* const* q28 = nullptr;
    int32_t w30 = 0;
    AnimItem* const* q38 = nullptr;
    float f40 = 0;
    uint8_t b44 = 0;
};

struct Obj50 {
    uint16_t h12 = 0;
};

struct InstBufVtbl {
    uint64_t vf28 = 0;         // the alignment
};
/// I+0x10, the instance buffer
struct InstBuf {
    const InstBufVtbl* q00 = nullptr;
    uint8_t* q18 = nullptr;    // the CPU mapping: element (slot k of instance i) at q18 + stride · (N·h84 + k)
    uint64_t q20 = 0;          // the pool offset of the same
    uint64_t q30 = 0;          // the memory pool (0: no flush)
    uint32_t w40 = 0;          // the element size
    uint16_t h48 = 0;
    uint8_t b4a = 0;
};

/// The instance buffer view the code builds at sp+0x8c0 (0x8009c7cc..0x8009c800) for f_80a3dfc0 / f_835b2450
struct InstBufView {
    InstBuf* q00 = nullptr;
    uint64_t q08 = 0;          // N · h[I+0x84] (umull)
    uint64_t* q10 = nullptr;   // &I+0x78
    uint16_t* q18 = nullptr;   // &I+0x88
};

/// [[[g_84cb5a08]+0xa0]]: the members' byte offsets in an element
struct InstLayout {
    int32_t w04 = 0, w10 = 0, w1c = 0, w28 = 0, w34 = 0, w40 = 0, w4c = 0, w58 = 0, w64 = 0, w70 = 0;
    int32_t wac = 0;
};

/// I, an entry of [X+0x10]
struct Instance {
    InstBuf* q10 = nullptr;
    const float* q28 = nullptr;    // the world sphere (x, y, z, r)
    uint64_t q78 = 0;
    uint16_t h84 = 0;
    uint16_t h86 = 0;
    uint16_t h88 = 0;
};

/// X = [model+0x48]
struct InstanceSet {
    Model* q08 = nullptr;          // M
    Instance* const* q10 = nullptr;
    uint16_t h22 = 0;
    uint16_t h24 = 0, h26 = 0, h28 = 0;
    float f40[12] = {};            // X+0x40..+0x6c: rows at +0x40, +0x50, +0x60 (x, y, z, +0xc not scaled)
    uint8_t b70 = 0;
    float f74 = 0, f78 = 0, f7c = 0, f80 = 0, f84 = 0, f88 = 0;   // min x, y, z, max x, y, z
    float f8c = 0, f90 = 0, f94 = 0, f98 = 0;                     // the sphere
};

/// The model (and M = [X+8], a model too)
struct Model {
    const ModelVtbl* q00 = nullptr;
    uint32_t w08 = 0;
    uint16_t h10 = 0, h12 = 0, h14 = 0;
    uint8_t b16 = 0;
    uint16_t h24 = 0;
    const uint16_t* q30 = nullptr;
    PassBits* q38 = nullptr;
    InstanceSet* q48 = nullptr;
    Obj50* q50 = nullptr;
    float* q60 = nullptr;          // the sphere (x, y, z, r)
    float f68[4] = {};
    const EventSinkVtbl* q90 = nullptr;   // the event sink at model+0x90
    uint64_t q98 = 0, qa0 = 0, qa8 = 0;
    const MatrixBuffer* qf8 = nullptr;
    ShapeEntry* q100 = nullptr;
    SphereRec* q118 = nullptr;
    const ShapeDef* const* q158 = nullptr;
    AnimCtl* q168 = nullptr;
    float f2d0 = 0, f2d4 = 0, f2d8 = 0;
    uint16_t h2fc = 0;
};

struct Ctx {
    uint32_t w3b2c = 0;
    float f3b40 = 0;
};

struct View {
    uint8_t b02 = 0;               // the first view's byte +2 (bit 0)
};

struct Globals {
    uint64_t g_84ca3148 = 0, g_84ca3158 = 0, g_84ca3100 = 0, g_84ca3010 = 0, g_84cb5d20 = 0, g_84cd98e8 = 0,
             g_84cd98e0 = 0;
    uint8_t g_84ca3058 = 0;        // the guard byte (bit 0: initialised; ldaprb)
    uint64_t g_84ca3050 = 0;       // the static the guard initialises
    uint64_t g_84ca3050_addr = 0;  // its address (x1 of the cast)
    uint64_t g_84ca3060 = 0;
    const InstLayout* layout = nullptr;   // [[[g_84cb5a08]+0xa0]]
    uint64_t g_84c9dee0 = 0, g_84c9ddc0 = 0;
    uint64_t g_84cad820 = 0, g_84cadbd0 = 0;   // the procs' values
};

/// What region A leaves in the frame for the dispatch and the later regions
struct Frame {
    // registers
    uint32_t F = 0;                // w2 / [sp+0x150] / x6 at the dispatch: w1 & h[model+0x10]
    uint32_t w27 = 0;              // [model+8] & [ctx+0x3b2c]
    // stack slots written by region A that the dispatch (0x8009c0f8..) or later regions read
    uint32_t sp104 = 0;            // w5
    Ctx* sp148 = nullptr;          // x4
    uint32_t sp158 = 0;            // w3, the view count
    const View* sp168 = nullptr;   // x2, the views
    Obj50* spe8 = nullptr;         // [model+0x50]
    uint32_t spb8 = 0;             // F & 8
    uint8_t sp180[6] = {};         // the dispatch flags: (F & 0x48) == 0x48 && !X, F bit 3, (F bit 3 && R+0x2c bit 5)
                                   // ? b[views+2] & 1 : 0, F bit 0, F bit 1, F bit 2
    uint8_t sp188[11][0xa8] = {};  // the view records (3 sub-records of 0x38 bytes each); see ccs_view_records_init
    EventRecord event;             // sp+0x188 before the records' init (overlaps record 0)
};

// ---- hooks (defined by the integration) --------------------------------------------------------------------------

/// The event sink's vfunc +0x10 at fn (model+0x90 as this); returns w0 (bit 0: has listeners)
uint32_t hook_event_sink_has(uint64_t fn, Model* owner);
/// The event sink's vfunc +0x00 at fn (model+0x90 as this, x1 = rec)
void hook_event_sink_invoke(uint64_t fn, Model* owner, const EventRecord* rec);
/// The inline sink's virtual member function: [[obj] + off] (guest memory, 0x8009d820)
uint64_t hook_pmf_virtual_fn(uint64_t obj, uint64_t off);
/// The inline sink's member function fn(obj, rec) (0x8009d830)
void hook_pmf_call(uint64_t fn, uint64_t obj, const EventRecord* rec);
/// f_800ac0c0 (145 instructions; the member function the inline sink calls directly when it is g_84cd98e0) (obj, rec)
void hook_f_800ac0c0(uint64_t obj, const EventRecord* rec);
/// model_shape_pass_bits_build 0x8051f560 (908 instructions): (R, model), R's per-entry pass bits
void hook_model_shape_pass_bits_build(PassBits* r, Model* model);
/// vfunc +0x2a0 when not g_84ca3148: (model, ctx, F, w27, views, view count)
void hook_model_vf2a0(uint64_t fn, Model* model, Ctx* ctx, uint32_t F, uint32_t w27, const View* views, uint32_t count);
/// The animation parameter's function P+0x10: s0 = fn(s0, s1, s2, x0 = arg)
float hook_anim_param_fn(uint64_t fn, float s0, float s1, float s2, uint64_t arg);
/// An animation item's vfunc +0x18 (item)
void hook_anim_item_vf18(uint64_t fn, AnimItem* item);
/// An animation item's vfunc +0x38 (item, x1 = model + 0xd8)
void hook_anim_item_vf38(uint64_t fn, AnimItem* item, Model* model);
/// vfunc +0x2e8 when not g_84ca3158: (model)
void hook_model_vf2e8(uint64_t fn, Model* model);
/// vfunc +0x1f0 when not g_84ca3100: (model, w1 = the list entry h[model+0x30 + 2k]) -> the shape def
const ShapeDef* hook_model_vf1f0(uint64_t fn, Model* model, uint32_t entry);
/// M's vfunc +0x68: (M, x1 = X+0x40, x2 = out (3 floats: the scale x, y, z), w3 = 0)
void hook_model_vf68(uint64_t fn, Model* m, float* x40, float out[3], uint32_t w3);
/// M's vfunc +0x00 when not g_84ca3010: (M, x1 = &g_84ca3050) -> the cast (null: none)
const Model* hook_model_cast(uint64_t fn, Model* m, uint64_t type_addr);
/// std_cxa_guard_acquire 0x83c61ca0 / its release 0x83c61cb0 on the guard g_84ca3058
int32_t hook_cxa_guard_acquire(uint8_t* guard);
void hook_cxa_guard_release(uint8_t* guard);
/// model_world_matrix_set_full 0x80828170 (1274 instructions): (I, x1 = [M+0x60], x2 = [M+0x48] + 0x40, w3, s0 =
/// f[[M+0x60]+0xc]); writes I's world matrix and its sphere [I+0x28] (docs/graphics/shadows.md "Recipe: instanced
/// models")
void hook_model_world_matrix_set_full(Instance* inst, const float* m_sphere, float* rows, uint32_t w3, float s0);
/// The instance buffer's vfunc +0x28 (B) -> the alignment (w0)
uint32_t hook_instbuf_align(uint64_t fn, InstBuf* b);
/// f_80a3dfc0 (164 instructions): (view, 0, g_84c9dee0), I: writes member 0 of the current slot
void hook_f_80a3dfc0(InstBufView* view, uint32_t w1, uint64_t x2);
/// f_835b2450 (147 instructions): (view, member, x2, slot), I: writes the member of the slot and its dirty bits
void hook_f_835b2450(InstBufView* view, uint32_t member, uint64_t x2, uint32_t slot);
/// [g_84cad820] (pool) -> flags (I: nvnMemoryPoolGetFlags; bit 2 tested)
uint32_t hook_nvn_pool_get_flags(uint64_t fn, uint64_t pool);
/// [g_84cadbd0] (pool, offset, size) (I: nvnMemoryPoolFlushMappedRange)
void hook_nvn_pool_flush(uint64_t fn, uint64_t pool, uint64_t offset, uint64_t size);

// ---- the ported region ---------------------------------------------------------------------------------------------

/// The stack view records' init, 0x8009bc84..0x8009bd38: in each of the 11 records, each of its 3 sub-records (0x38
/// bytes) gets +0x00..+0x23 zero but b+0x1b = 4, f+0x24 = 0, f+0x28 = 1, b+0x2c = 0, w+0x30 = 0 (+0x2d..+0x2f and
/// +0x34..+0x37 not written)
void ccs_view_records_init(uint8_t (&rec)[11][0xa8]);

/// cull_cpu_shapes region A: returns the dispatch index (0..63; the entry is [0x84c30038 + 16 · index])
uint32_t ccs_entry(Model& model, uint32_t flags, const View* views, uint32_t view_count, Ctx& ctx, uint32_t w5,
                   Globals& g, Frame& fr);

}  // namespace hr::port::ccs
