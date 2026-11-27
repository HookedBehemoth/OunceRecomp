// Verified against 0x8009f9f8 .. 0x8009fdf8, 0x800a1e9c .. 0x800a2008, 0x800a2754 .. 0x800a2768, 0x800a2c84 .. 0x800a2c90, 0x800a34cc .. 0x800a34e0, 0x800a37b0 .. 0x800a382c, 0x800a38dc .. 0x800a3950, 0x800a398c .. 0x800a3ad0, 0x8360aa50 .. 0x8360ab90, 0x8366c1d0 .. 0x8366c580 by line on 2026-11-27: 0 deviations fixed
// The plain-struct inputs of the env cube faces' model cull: the inline copy in cull_cpu_shapes (region E1,
// hr/port/ccs_cascades.cpp), its standalone model_cube_cull 0x8366c1d0 (hr/port/model_cube_cull.cpp) and
// cull_cube_record_add 0x8360aa50 (hr/port/cube_record_add.cpp). Fields are named by their engine offset.
//
// Owners: "game logic" (from a capture), "port" (another port writes it), "U" (writer not found).
//
// The set is the env cube capture manager's: [ctx+0x30f0] is the manager that pass_env_cube_capture_gate 0x80288be0
// reads as [x0+0x1f0] with the same [[..+8]+0x540] == 1 gate (hr/renderer.cpp: "the cube cull"); its +0xf18 is the
// face count of this frame and +0xf20 the face cameras (C, 0x8009fb3c..0x8009fb58; that they are the cube faces is
// what hr/renderer.cpp's own reading says, I). The brief's name "the sun cascades" is not what this code reads.
#pragma once

#include <cstdint>

#include "port/camera_aabb_test.h"

namespace hr::port {

/// A face camera c = [set + 8 + 8k] (game logic: the env cube camera; writer U)
struct CcsCubeCamera {
    float f008[4][4] = {};      // c+0x08..+0x47: four planes (nx, ny, nz, d), view space (ld4: plane j = f008[j])
    float f108[4][4] = {};      // c+0x108..+0x147: the view matrix by columns (x, y, z, translation), lanes 0..3
    float f1c8 = 0;             // the near distance
    float f1cc = 0;             // the far distance
    CameraWorldBounds b1f0;     // c+0x1f0..+0x267: the world planes and box (camera_aabb_test)
};

/// The shadow-style record (0x18 bytes) the cull writes into the set's record buffer (port: written here)
struct CcsShadowRecord {
    uint64_t q00 = 0;           // the key: h[shape+0x22] << 48 | (b[shape+0x20] | key60 << 8) << 12
    uint32_t w08 = 0;           // the face mask
    uint16_t h0c = 0;           // 0
    uint16_t h0e = 0;           // (lod & 0xf) << 6 | (h[shape+0x1e] << 2 & 0x10) | (the material nibble & 0xf)
    const struct CcsShape* q10 = nullptr;   // the shape
};

/// [set+0x210] (game logic: the frame's record buffer)
struct CcsRecordBuffer {
    int32_t w08 = 0;            // the capacity (records)
    CcsShadowRecord* q10 = nullptr;
};

/// [set+0x218 + 8·sel] (game logic: I, the cube key jobs' lists, hr/renderer.cpp's mgr+0x48 / mgr+0x148 keys)
struct CcsKeyList {
    CcsShadowRecord** q20 = nullptr;   // the entries (no capacity test in the code, C)
    int32_t w2c = 0;                   // the counter (ldadd in the engine)
};

/// The face set: [ctx+0x30f0] + 0xf18 (x1 of model_cube_cull; game logic)
struct CcsCubeSet {
    int32_t w00 = 0;                         // mgr+0xf18: the face count this frame (read signed)
    int32_t w04 = 0;                         // mgr+0xf1c: the LOD limit (min with b[model+0x17] - 1)
    const CcsCubeCamera* q08[64] = {};       // mgr+0xf20..+0x111f: the face cameras
    int32_t* q208 = nullptr;                 // mgr+0x1120: the record counter (ldadd in the engine)
    CcsRecordBuffer* q210 = nullptr;         // mgr+0x1128
    CcsKeyList* q218[2] = {};                // mgr+0x1130, +0x1138: list 1 when the material nibble & 6
};

/// [ctx+0x2f08]
struct CcsCtx2f08 {
    uint8_t b540 = 0;                        // == 1: the cube capture runs (the gate's [[x0+8]+0x540])
};

/// x4, the calc context (only the fields this region reads)
struct CcsCtx {
    CcsCubeSet* q30f0_f18 = nullptr;         // [ctx+0x30f0] + 0xf18, null when [ctx+0x30f0] is null
    const CcsCtx2f08* q2f08 = nullptr;
};

/// [model+0] (code addresses, guest)
struct CcsModelVtbl {
    uint64_t vf1f0 = 0;                      // the shape of an index (default g_84ca3100: [[model+0x158] + 8·index])
    uint64_t vf258 = 0;                      // the cube cull (default 0x8366c1d0, model_cube_cull)
};

/// [model+0x90] (the embedded query object's vtable, guest addresses)
struct CcsModel90Vtbl {
    uint64_t vf00 = 0;                       // the query: may change the bounds copy (hook_ccs_cube_query)
    uint64_t vf10 = 0;                       // the gate (hook_cull_sphere_gate; g_84cb5d20: 1, 0x8366cb30: 0)
};

/// [model+0x38] (port: the model resource)
struct CcsModel38 {
    const uint8_t* q08 = nullptr;            // the material table, 0x14 bytes each: b+0 bits 2..3 (casts into the
                                             // cube), b+0x10 bits 0..3 the nibble (bits 1..2: list 1)
    uint32_t w18 = 0;                        // written: bit 5 + sel, the lists the model went into
    uint8_t b24 = 0;                         // bit 5: the cube cull runs
};

/// [model+0x48], the instance set X (port)
struct CcsInstanceSet {
    float f74[3] = {};                       // X+0x74..+0x7c: the AABB min (world)
    float f80[3] = {};                       // X+0x80..+0x88: the AABB max
};

struct CcsShape;

/// x0, the model (port / game logic)
struct CcsModel {
    const CcsModelVtbl* q00 = nullptr;
    uint32_t w0c = 0;                        // written: the views' result (0x8009f9fc)
    uint16_t h12 = 0;                        // bit 2: the query moves the sphere; bit 3: the query moves the box
    uint8_t b17 = 0;                         // the LOD count
    uint16_t h24 = 0;                        // the shape count
    const uint16_t* q30 = nullptr;           // the shape indices (h24)
    CcsModel38* q38 = nullptr;
    const CcsInstanceSet* q48 = nullptr;
    const float* q60 = nullptr;              // the sphere (x, y, z, r), world
    const CcsModel90Vtbl* q90 = nullptr;     // the vtable of the object at model+0x90
    const void* o90 = nullptr;               // &model+0x90 (the hooks' this)
    const CcsShape* const* q158 = nullptr;   // the shapes
};

/// [shape+0x68]
struct CcsShape68 {
    int32_t w1f8 = 0;                        // the key's middle field (the default vfunc +0x60 with 7)
};

/// [shape+0]
struct CcsShapeVtbl {
    uint64_t vf60 = 0;                       // default g_84cb5d88: [[shape+0x68]+0x1f8]
};

/// A shape item (port: the model's shapes)
struct CcsShape {
    const CcsShapeVtbl* q00 = nullptr;
    const CcsModel* q08 = nullptr;           // the owner model (its [+0x38]+8 material table)
    uint16_t h1a = 0;                        // the material index
    uint16_t h1e = 0;                        // bit 2: record h0e bit 4
    uint8_t b20 = 0;
    uint16_t h22 = 0;
    const CcsShape68* q68 = nullptr;
};

/// The query object's vfunc 0 record (inline: sp+0x8c0..+0x907; model_cube_cull: sp+0x28..+0x6f)
struct CcsCubeQuery {
    uint32_t w00 = 0;                        // 2: the sphere, 3: the box
    const CcsModel* q08 = nullptr;
    uint64_t q10 = 0, q18 = 0;               // 0
    uint32_t w20 = 0;                        // the face index (w24 above it is not written, U)
    const CcsCubeCamera* q28 = nullptr;      // the face camera
    float* q30 = nullptr;                    // kind 2: the sphere copy (x, y, z, r); kind 3: null
    float* q38 = nullptr;                    // kind 3: the box min copy (x, y, z); kind 2: null
    float* q40 = nullptr;                    // kind 3: the box max copy; kind 2: null
};

/// The globals the code compares vtable slots with (code addresses, guest; system)
struct CcsCubeGlobals {
    uint64_t g_84ca3100 = 0;                 // the default model vfunc +0x1f0
    uint64_t g_84cb5d20 = 0;                 // a query gate that returns 1 (inlined as 1)
    uint64_t g_84cb5d88 = 0;                 // the default shape vfunc +0x60
};

constexpr uint64_t kModelCubeCullDefault = 0x8366c1d0;   // adrp + add at 0x8009fb5c (an image constant)
constexpr uint64_t kQueryGateOff = 0x8366cb30;           // `mov w0, wzr; ret` (0x800a2754)

/// HOOK (virtual, [[model+0x90]+0x10] called with model+0x90): the query gate; bit 0 read. Declared in
/// hr/port/cull_instances_view.h, the same slot cull_instances_view calls.
uint32_t hook_cull_sphere_gate(const void* o90);

/// HOOK (virtual, [[model+0x90]+0] called with model+0x90 and the record): may rewrite the copy the record points to
/// (the slot hook_cull_sphere_adjust calls in cull_instances_view, with this region's kind 2 / 3 records)
void hook_ccs_cube_query(const void* o90, CcsCubeQuery& q);

/// HOOK (virtual, [[model+0]+0x1f0] with (model, index)) when it is not g_84ca3100: the shape of the index
const CcsShape* hook_ccs_model_shape(const CcsModel& model, uint32_t index);

/// HOOK (virtual, [[shape+0]+0x60] with (shape, 7)) when it is not g_84cb5d88: the key's middle field
int32_t hook_ccs_shape_key(const CcsShape& shape, uint32_t which);

/// HOOK (virtual, [[model+0]+0x258] with (model, set, box)) when it is not 0x8366c1d0: the model's cube cull,
/// w0 the result (as model_cube_cull)
uint32_t hook_ccs_model_cube_cull(CcsModel& model, CcsCubeSet& set, bool box);

}  // namespace hr::port
