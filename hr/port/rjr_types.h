// Verified against 0x80084de0 .. 0x800894f4 (the fields the rjr_* ranges read) by line on 2026-11-27: 1 deviation fixed
//   1 change: RjrItem gains q70 ([SI+0x70], f_83607df0's second argument: rjr_program's fix). Not checked here (outside
//   the ranges): RjrView q2d0's copy into ctx+0xe8 (0x80085724), RjrKey w04 / q18 / w28 / w30 / w4c, P+8 -> ctx+0x38.
// render_job_record 0x80084de0: the structs its draw path reads (hr/port/rjr_*.cpp). Offsets are the engine's; a field
// named by offset is one whose meaning is not known beyond the use cited. docs/graphics/injection.md "Step 1".."Step 4"
// is the prose of the queue, the pass key, the items and the shape item.
//
// Owners: Q, K, P, the views: game logic (the frame's render jobs; U for the writers of most fields). The record and
// the shape item: port (cull_cpu_shapes, hr/port/ccs_shapes.cpp; the shape item's setup draw_binding_entries_init
// 0x80521a70). SR: file + load (shape_material_list_driver 0x80443000). The FSHP / meshes / boxes:
// hr/port/ccs_submesh_runs.h, hr/port/cull_submesh_next_visible.h.
#pragma once

#include <cstdint>

#include "port/ccs_submesh_runs.h"
#include "port/cull_frustum_aabb.h"
#include "port/cull_submesh_next_visible.h"

namespace hr::port {

struct RjrItem;

/// A record of the queue (0x18; cull_cpu_shapes' CcsShRecord): only +8, +0xe, +0x10 are read here
struct RjrRecord {
    uint64_t q00 = 0;               // the sort key: not read by render_job_record (C: the 0x40 clone's loads)
    uint32_t w08 = 0;               // the pass mask (& K+0)
    uint16_t h0c = 0;
    uint16_t h0e = 0;               // bits 0..3 the state class, bit 4 the state group, bits 6..9 the LOD L, bit 10
    const RjrItem* q10 = nullptr;   // SI
};

/// Q, the draw queue (x0)
struct RjrQueue {
    uint8_t b08 = 0;                // bit 0: the job mask's 0x10 (K+0x18 bit 23, P+0xa bit 0 clear)
    const RjrRecord* const* q20 = nullptr;   // the records (sorted: queue order is the draw order)
    int32_t w2c = 0;                // the record count
};

/// x5: the chunk's range in Q
struct RjrRange {
    int32_t w00 = 0;                // start
    int32_t w04 = 0;                // count; -1: to w[Q+0x2c]
};

/// A view of P (0x480 bytes, [P+0x18] + 0x480·i)
struct RjrView {
    const CcsOccluder* q2d0 = nullptr;   // the occluder (taken when h[P+0xc] bit 4)
    int32_t w2e8 = 0;                    // the index-count threshold: a submesh with fewer indices skips the occluder
    const CullVolume* v2f0 = nullptr;    // &view+0x2f0, the cull volume
    uint8_t b46a = 0;                    // bit 2 into ctx bit 6; bit 0 set by the recorder
};

/// P, the render context (x4)
struct RjrPass {
    uint8_t b08 = 0;                // the view slot: ctx+0x38 (the per-view lists [SI+0x78] and blocks)
    uint8_t b09 = 0;
    uint8_t b0a = 0;                // bit 0: job mask 0x10; bit 2: ctx+0x5c bits 2..6 stay clear
    int8_t b0b = 0;                 // compared (signed) with ctx+0x63: draw flag 2
    uint16_t h0c = 0;               // bit 1, 3, 4 (the occluder), 5 (no draw flags), 6, 7
    int8_t b0e = -1;                // the first view seen with K+0x18 bit 30 (written)
    uint32_t w10 = 0;               // the view count
    RjrView* q18 = nullptr;
    float f560 = 0, f564 = 0;       // two state values the recorder sets per job (hooks)
};

/// The view record K = the queue's copy of the pass key (0xe0, matched by crc32 at 0x80084e18..)
struct RjrKey {
    uint32_t w00 = 0;               // the pass's item mask
    uint32_t w04 = 0;               // its low byte: the pass byte (ctx+0x39)
    uint32_t w08 = 0;               // the view index (ctx+0x63 when != 0xff)
    uint32_t w0c = 0;               // != 0xffff: job mask 4
    uint64_t q18 = 0;               // the pass flags (bits 23, 24, 25, 26, 29, 30, 31, 33 read here)
    uint32_t w28 = 0;               // ctx+0x61
    uint32_t w30 = 0;               // ctx+0x62: the pass slot override (0xff: none)
    uint32_t w4c = 0;               // the state class mask (ctx+0x68 / +0x6c)
    uint64_t vt50_10 = 0;           // the function [[K+0x50]]+0x10
};

/// The precompiled draw list of a LOD ([SR+0x638] + 0x270·L)
struct RjrDrawList {
    uint64_t q50 = 0;               // the command list handle
    uint8_t b58 = 0;                // bit 0: valid
    int32_t w268 = 0;               // its triangle count
};

/// SR, the shape resource ([SI+0x68])
struct RjrShapeRes {
    const CcsFshp* q08 = nullptr;   // S, the FSHP
    const RjrDrawList* q638 = nullptr;
    uint8_t b69e = 0;               // the geometry mode
    uint8_t b69f = 0;               // 0 indexed, 1 mesh tasks (w6a4), 2 mesh tasks ((w6a4 + 31) >> 5)
    uint32_t w6a4 = 0;
};

/// X, the model's per-view block list ([[M+0x40] + 0x100·ctx+0x38 + 0x68])
struct RjrBlockList {
    uint16_t h0c = 0;
    uint8_t b0f = 0;
    uint32_t w18 = 0;               // the dirty byte count
    uint8_t* q20 = nullptr;         // the dirty bytes (written: |= 1)
    uint64_t h50 = 0;               // the handle hook_rjr_block_address takes (&X+0x50)
};

/// M = [SI+8], the item's model
struct RjrModel {
    RjrBlockList* const* q40_68 = nullptr;   // [[M+0x40] + 0x100·v + 0x68], indexed by v (null: none)
    uint64_t q48 = 0;               // != 0: no block bind
    uint64_t vt1e8 = 0;             // the function [[M]+0x1e8]
    uint16_t hf4 = 0;               // the block count per view (the default vfunc +0x1e8)
    const CcsShapeEntry* q100 = nullptr;     // the shape entries (0x70)
};

/// A per-view submesh list Lr = [SI+0x78] + 0x18·v (cull_cpu_shapes' CcsSubmeshList, with +8)
struct RjrSubmeshList {
    const CcsRun* q00 = nullptr;    // the runs (6 bytes, ending {0, 0, 0}: count 0)
    const CcsRun* q08 = nullptr;    // a second run list (null: none): the runs drawn are the intersection
    int8_t b10 = -1;                // the LOD the list is for (signed: 0xff never matches)
};

/// An entry of the item's program table ([SI+0x60] + b[SI+0x5f]·e; draw_binding_entries_init 0x80521c78)
struct RjrProgEntry {
    uint64_t q00 = 0;               // [SR+0x18 + 0x40u]: the slot's g3d program (0: no draw)
    uint64_t q08 = 0;               // [SR+0x20 + 0x40u]: the program object draw_material_bind binds
};

/// SI, the shape item
struct RjrItem {
    uint64_t vt58 = 0;              // the function [[SI]+0x58]: the drawer (default [g_84cb5dc0])
    const RjrModel* q08 = nullptr;
    uint16_t h18 = 0;               // the shape index in [M+0x100]
    uint16_t h1e = 0;               // bits 4..7: the LOD limit
    uint8_t b2c[15] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};   // pass byte -> slot (identity, 0x80521ccc)
    int8_t b3b[23] = {};            // slot -> entry (b[SR+0x5d0 + slot], 0x80521b00; -1: not drawn)
    uint32_t w54 = 0;               // the path flags (& the draw flags); bits 3, 4 |= by draw_binding_entries_init 0x80521e10
    uint16_t h5c = 0;               // the instance count
    uint8_t b5f = 0;                // the entry stride
    const uint8_t* q60 = nullptr;   // the entries (RjrProgEntry at q60 + b5f·e)
    const RjrShapeRes* q68 = nullptr;
    const void* q70 = nullptr;      // f_83607df0's second argument (draw_binding_entries_init 0x80521df0; U)
    const RjrSubmeshList* q78 = nullptr;
    const void* q80 = nullptr;      // the occlusion query object (the gating calls)
};

/// The command holder a1 (x1): a1+8 is draw_elements_instanced's holder (its +0xd0 = a1+0xd8 the command buffer)
struct RjrJob {
    uint64_t q0d8 = 0;              // the command buffer
};

/// The recorder's draw context ctx = sp+0x108 (draw_material_bind's x0); offsets from ctx
struct RjrCtx {
    uint64_t q00 = 0;               // K+0x18 | 0x8000 / 0x50000 | (view b46a & 4) << 4 (0x80085638)
    const RjrPass* q18 = nullptr;   // P (sp+0x120)
    const RjrJob* q28 = nullptr;    // a1 (sp+0x130)
    uint8_t b38 = 0;                // b[P+8] (0x800856b4)
    uint8_t b39 = 0;                // b[K+4]: the pass byte (0x80085654)
    uint8_t b3b = 0;                // the geometry mode last set (0)
    int32_t w50 = 0;                // the triangle count (sp+0x158, accumulated)
    int32_t w54 = 0;                // w[view+0x2e8] (sp+0x15c; 0 without a view)
    uint8_t b5a = 0xff;             // the state class last set (sp+0x162)
    int8_t b5b = -1;                // the state group last set (sp+0x163)
    uint32_t w5c = 0;               // flags (sp+0x164): bit 5 the precompiled lists, bit 14 the geometry mode 1
    uint8_t b61 = 0;                // b[K+0x28]
    uint8_t b62 = 0xff;             // b[K+0x30]: draw_material_bind's slot override
    uint8_t b63 = 0xff;             // the view index (b[K+8], 0xff: none)
    uint32_t w68 = 0;               // the state class mask (sp+0x170)
    const CcsOccluder* qe8 = nullptr;   // the occluder (sp+0x1f0; null: none)
    uint8_t* q168 = nullptr;        // the per-core scratch (sp+0x270)
    uint32_t w170 = 0;              // its free bytes (sp+0x278)
};

}  // namespace hr::port
