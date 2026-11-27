// Verified against vegetation_ctx_update 0x80587c80..0x8058c690 by line on 2026-11-27: 2 deviations fixed (the light
// test's near compare 0x8058a01c / 0x80589944 and the far band's b.le 0x80589310 for unordered values)
//
// Translation unit (I): the culling context's per-frame UboCtx update, between cull_frame_begin's other steps and the
// light-list code it inlines. Caller (C): cull_frame_begin (args = C + x23: a 0x32-byte copy of [[..+0x2c8]]+0x140).
//
// What it does, in order:
//   A. flips the current-copy nibble of every UboCtx copy object (view +0x488, 0x88 each) and of UboBindless (C+0x2a8)
//      and recomputes their CPU pointers (+0x18 / C+0x2c0);
//   B. runs the update vfunc +0x50 of the context's ready objects (C+0x280 list);
//   C. reads the stage foliage parameters (param node A = [[C+0x2a90]+0x150], cast type g_84ca3288) and its child node B
//      (A's +0x40 / +0x48, cast type g_84ca3298), the gamedata flags 0xcea220d3 / 0xebaec07f, the args overrides;
//   D. five times (copy index i < count ? i : 0) writes the copy's members m0..m13: the view matrix product, the
//      planes, the 0x120-byte frustum block, the sun plane dots, the eye, the flags word, the wind, the 0x430-byte
//      parameter block G (with up to 8 point lights and 12 line lights sorted by distance: the light lists are
//      re-ordered in place), the unit / grid prefix counts; then flushes the copy;
//   E. writes the GPU addresses of the scene's unit / grid / draw-list blocks into UboBindless and flushes it.
//
// Game state stays input (the structs below, each field with its guest offset) or a hook (CtxUpdateHooks).
// U (not determined by static reading):
//   - the wind words when [[g_84c9e898]+0x578] is absent: the registers keep the previous iteration's values (the
//     first iteration: uninitialised stack). The port keeps `wind_carry` across iterations and starts from the input.
//   - the alignment vfunc +0x28 is called twice before each member write when it is not the default; its results
//     there are unused and the calls are not reproduced (assumed pure).
//   - the mutexes C+0x3a8 / C+0x13d0 around the light lists are not modelled.
// C (not modelled, no effect): f_8058cac0 (a parameter getter, result unused) after the 8th point / 12th line light; the
// zero fills of the unused light entries (G is cleared each iteration); the stack node's destructor; math_powf is
// std::pow as in hr/scene_inputs.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "port/foliage/task_block_fill.h"
#include "port/foliage/types.h"

namespace hr::port::foliage {

/// ubo_alignment_get 0x8002a580 (agl::UniformBlock's slot +0x28, also in [g_84cb56e0]): returns 0x100
constexpr GuestAddr kUboAlignmentGet = 0x8002a580;
/// The NaN pattern the args use for "not set"
constexpr uint32_t kArgUnset = 0x7fc00000;

// ---- the parameter nodes (gsys parameter objects; the walk of param/param_node.h) ----

enum class VegeParamCast : uint8_t {
    kStage,   // g_84ca3288: the stage foliage parameters (node A and its parents; f_82c0bf10 / f_80c61c40 walk the same)
    kChild,   // g_84ca3298: the child node B and its parents
};

struct VegeParamLink {
    GuestAddr object = 0;      // +0x00 (0: dead)
    uint32_t generation = 0;   // +0x0c
};

/// A parameter node: `bytes` is the engine part read by offset (own bytes and fields); the link and the child
/// pointers as members
struct VegeParamNode {
    uint8_t bytes[0x100] = {};               // own bytes (bit 0: the field is this node's) and the fields
    uint64_t has_parent = 0;                 // +0x10
    const VegeParamLink* link = nullptr;     // +0x18
    uint32_t generation = 0;                 // +0x20
    const VegeParamNode* child_40 = nullptr; // +0x40 (node A): B when (F+0x2b0 & 0x40000) or [[g_84ca2e00]+0x20]
    const VegeParamNode* child_48 = nullptr; // +0x48 (node A): B otherwise
};

// ---- the UboCtx copies and UboBindless (0x88-byte agl block objects) ----

struct UboCopy {
    GpuBlock block;                         // vtable +0x28 alignment, pool +0x30, size +0x40, count +0x48, copies +0x4a
    std::vector<BlockMember> members;       // [[+0x10]]
    GuestAddr pool_offset = 0;              // +0x20
    uint64_t cpu_base = 0;                  // [[[+0x38]+0x10]+0x100] (0 when +0x38 or its +0x10 is null)
    uint8_t flags_4b = 0;                   // +0x4b: bit 3 the stride table's column 3
    uint64_t data = 0;                      // +0x18: written by A (the current copy's CPU address)
};

// ---- the context's object list (C+0x278 count, C+0x280 pointers) ----

struct CtxObject {
    GuestAddr address = 0;
    uint32_t flags_c = 0;                   // +0x0c: (flags & 3) == 3 selects the object
    bool ready_default = true;              // vtable +0x20 == [g_84ca3020] (no call; ready)
};

// ---- the light lists ----

/// A point light node (fields at negative offsets from the list link p)
struct PointLight {
    float pos[3] = {};                      // p-0x18
    float radius = 0;                       // p-0xc
    float dist2 = 0;                        // p-0x8 (written)
    uint8_t b0 = 0, b1 = 0, b2 = 0;         // p-0x4, -0x3, -0x2
};

/// A line light node
struct LineLight {
    float p[3] = {};                        // n-0x28
    float q[3] = {};                        // n-0x1c
    float radius = 0;                       // n-0x10
    float dist2 = 0;                        // n-0xc (written)
    uint8_t negate = 0;                     // n-0x8: bit 0 stores -length
    uint8_t mask = 0;                       // n-0x7: bit 0 sets the entry's mask bit
};

// ---- the scene culling object's records section D / E read ----

struct BlockRing {
    uint32_t index = 0, count = 0;          // element (index < count ? index : 0) (smaddl)
    std::vector<GpuBlock> blocks;
};
struct BlockListRing {
    uint32_t index = 0, count = 0;          // 0x28 lists: +0x10 index, +0x18 count, +0x20 base
    std::vector<BlockRing> lists;
};
struct CtxUnitRecord {                      // scn+0x598 + set * 0x90 + kind * 0x48
    uint8_t flags = 0;                      // +0x08: bit 0 filled
    uint32_t count = 0;                     // +0x20
    BlockRing headers;                      // +0x1c index, +0x28 count, +0x30 base
    BlockListRing lists;                    // +0x1c index, +0x38 count, +0x40 base
};
struct CtxGridRecord {                      // scn+0x878 + u * 0x130
    uint8_t loaded = 0;                     // +0x08 (grid 0: bit 0 for the counts; == 1 elsewhere)
    uint32_t cell_count = 0;                // +0x14
    GpuBlock header;                        // +0x38
    BlockRing draw_list;                    // +0x118 index, +0x120 count, +0x128 base
};

struct CtxScene {
    CtxUnitRecord units[2][2];              // [set][kind]
    BlockRing draw_lists[2];                // scn+0x6e0 / +0x720: index, count, base
    CtxGridRecord grids[6];
    float c20 = 0, c24 = 0, c28 = 0, c2c = 0, c30 = 0, c34 = 0;   // +0xc20..+0xc34
    float d50 = 0, d54 = 0;                 // +0xd50 / +0xd54
    uint32_t e88[4] = {};                   // +0xe88..+0xe94
};

/// A 9-byte {f0, f4, enable byte} the band helpers read (f_82c24cc0)
struct BandParam {
    float f0 = 0, f4 = 0;
    uint8_t enable = 0;                     // +8 (== 1)
};

// ---- the inputs ----

/// The args (a2: 0x32 bytes). Unset words hold kArgUnset.
struct CtxArgs {
    uint8_t mode = 0;               // +0x00: the far-band logic's "on" (with F+0x2b8 bit 22 / 24)
    uint32_t w04 = kArgUnset;       // +0x04 -> G+0x14
    uint32_t w08 = kArgUnset;       // +0x08 -> flags bit 0, G+0x15c
    uint32_t w0c = kArgUnset;       // +0x0c -> the band {x, y}
    uint32_t w10 = kArgUnset;       // +0x10 (written 0 when w0c is set and this is unset)
    uint32_t w14 = kArgUnset;       // +0x14 -> G+0xc8
    uint32_t w18 = kArgUnset;       // +0x18 -> G+0xe0
    uint8_t b1c = 0;                // +0x1c -> flags << 18
    uint8_t b1d = 0;                // +0x1d: bit 0 the overrides below
    float f20 = 0, f24 = 0, f28 = 0, f2c = 0;   // +0x20..+0x2c
    uint8_t b30 = 0;                // +0x30: clears flags 0xa
    uint8_t b31 = 0;                // +0x31 -> flags << 5
};

/// The view ([C+0x2a0] + i * 0x498): its byte image (offsets as the code reads them) and the two matrices
struct CtxView {
    uint8_t bytes[0x470] = {};      // +0x10 eye, +0x28 dir, +0x34, +0x38, +0x48 planes, +0x148 matrix, +0x208/+0x20c,
                                    // +0x230.. planes, +0x2bc 0x120 bytes, +0x3dc sun, +0x3ec..+0x468
    float mat_a[12] = {};           // [+0x470]: 3 vec4
    float mat_b[16] = {};           // [+0x478]: 4 vec4
    std::vector<UboCopy>* copies = nullptr;   // +0x480 count (ldrsw), +0x488 base
    uint32_t word0 = 0;             // +0x00: the object update's argument
};

/// The context's fields
struct CtxState {
    uint32_t w118 = 0;              // +0x118: the flags word's base
    float f11c = 0;                 // +0x11c
    uint8_t b139 = 0;               // +0x139: & 0x18
    uint32_t w348[0x58 / 4] = {};   // +0x348..+0x39c (as words; floats by bits)
    UboCopy bindless;               // +0x2a8: UboBindless (+0x2c0 data, +0x2c8 offset, +0x2d8 pool, +0x2e0 cpu)
    std::vector<CtxObject> objects; // +0x278 / +0x280
    float f2a3c = 0;                // +0x2a3c
    uint32_t w2a40 = 0;             // +0x2a40
    float f2a48_34 = 0, f2a48_3c = 0, f2a48_40 = 0;   // C+0x2a48 object's +0x34 / +0x3c / +0x40
    float f2a74 = 0;                // +0x2a74 (written)
    const VegeParamNode* stage = nullptr;   // [[C+0x2a90]+0x150] (null: no stage / no node)
    std::vector<PointLight> point_lists[2]; // C+0x3d0 + k * 0x800, selected by w[C+0x3c8] (< 2, else 0)
    uint32_t point_select = 0;
    std::vector<LineLight> line_lists[2];   // C+0x13f8 + k * 0xb20, selected by w[C+0x13f0]
    uint32_t line_select = 0;
};

/// Globals
struct CtxGlobals {
    uint64_t flags_2b0 = 0;         // [[g_84c9f2c8]+0x2b0]: & 0x40000
    uint64_t flags_2b8 = 0;         // [[g_84c9f2c8]+0x2b8]: bits 22..26
    uint32_t w_2e00_20 = 0;         // [[g_84ca2e00]+0x20]
    BandParam d611dc, d611e8, d611f4;   // g_84d611dc / e8 / f4 (g_84d611ec = d611e8.f4)
    float ef4 = 0;                  // [[[g_84c9e740]+0x1e8]+0xef4]
    bool has_wind = false;          // [[g_84c9e898]+0x578] != 0
    bool wind_default = true;       // its vtable +0x148 == [g_84cad020]
    uint32_t wind[8] = {};          // the source's +0x12bc..+0x12d8 (default slot)
    uint32_t wind_carry[8] = {};    // U: the registers' values before the first iteration
};

struct CtxUpdateHooks {
    virtual ~CtxUpdateHooks() = default;
    /// A block's alignment vfunc +0x28 when it is neither kUboAlignmentGet nor kSsbAlignmentGet
    virtual uint32_t block_alignment(const GpuBlock& block) = 0;
    /// The host view of `size` bytes at the CPU address (a copy's +0x18, C+0x2c0)
    virtual uint8_t* cpu_map(uint64_t cpu_address, uint32_t size) = 0;
    virtual uint32_t memory_pool_flags(GuestAddr pool) = 0;
    virtual void memory_pool_flush(GuestAddr pool, uint64_t offset, uint64_t size) = 0;
    /// The object's vfunc +0x20 (when not the default): bit 0 ready
    virtual bool object_ready(GuestAddr object) = 0;
    /// The object's vfunc +0x50(object, view word 0)
    virtual void object_update(GuestAddr object, uint32_t view_word0) = 0;
    /// The parameter object's vfunc 0 (object, &type static): the node, or null
    virtual const VegeParamNode* param_cast(GuestAddr object, VegeParamCast type) = 0;
    /// The gamedata flag tables of [g_84c9e180] by hash (the open-addressed probes): table 1 (+0x20 slots, +0x18
    /// entries of 0x18): -1 not found, else the entry's byte +0x16; table 2 (+0x80 slots, +0x78 entries of 0x40): -1
    /// not found, else 1 when the entry's vfunc +0x20 >= 1 and [[entry+0x28]] bit 0, else 0
    virtual int32_t gamedata_table1(uint32_t hash) = 0;
    virtual int32_t gamedata_table2(uint32_t hash) = 0;
    /// gamedata_get_bool([g_84c9e180], &out, "…" at 0x81f4c6b5)
    virtual bool gamedata_get_bool_81f4c6b5() = 0;
    /// After C+0x2a74 changed: the f_80dee360 call through [[[g_84c9e740]+0x1e8]+0xba8] and C+0x2a60 (its gates are
    /// game state; the integration evaluates them)
    virtual void stage_param_78_changed(float value, float previous_2a74) = 0;
    /// The value at 0x805882c8..0x8058836c: [g_84c9e108]'s entry 0x1a17bbc8 through f_803a8c20 (or f_803e2a60 /
    /// f_802d4280); 1.0 when absent (as bits)
    virtual uint32_t environment_value() = 0;
    /// The wind source's vfunc +0x148(source, k) when not the default: 4 words
    virtual void wind_words(uint32_t k, uint32_t out[4]) = 0;
};

/// vegetation_ctx_update 0x80587c80(C, view, args)
void vegetation_ctx_update(CtxState& ctx, CtxView& view, CtxArgs& args, const CtxScene& scene,
                           const CtxGlobals& globals, CtxUpdateHooks& hooks);

/// f_82c24cc0 (p, view+0x38): {(s·s)·r, r} or {0, -1} when p's byte 8 is not 1
void band_far(const BandParam& p, float view_38, float out[2]);
/// f_82c24d30 (p = {byte, f4, f8}, view+0x38)
void band_near(uint8_t enable, float f4, float f8, float view_38, float out[2]);

}  // namespace hr::port::foliage
