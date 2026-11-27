// Verified against 0x8009fa10 .. 0x8009fffc, 0x800a2740 .. 0x800a2750, 0x800a2ba4 .. 0x800a2ba8, 0x800a2c3c .. 0x800a2c44, 0x800a2cb0 .. 0x800a2d90, 0x800a2f28 .. 0x800a2f2c, 0x800a2f68 .. 0x800a3284 (F's blocks), 0x800a34c4 .. 0x800a34c8, 0x800a3714 .. 0x800a3734, 0x800a3c6c .. 0x800a3c80, 0x80521420 .. 0x805215ac, 0x80b96390 .. 0x80b9651c, 0x8051a860 .. 0x8051a994 by line on 2026-11-27: 0 deviations fixed
// The plain-struct inputs of cull_cpu_shapes's region F (hr/port/ccs_model80.cpp: the model manager's shadow-list
// submit, f_8051a9a0, inlined at 0x8009fa8c..0x8009fff8) and of its leaf callees (hr/port/lds_casters_add.cpp,
// hr/port/scene_b08_shapes_add.cpp). Fields are named by their engine offset; a known role is in the comment.
// Pointers between the structs stand for the engine's pointers; the ports never read engine memory.
//
// Owners: "game logic" (written by the game's update, comes from a capture), "file" (a file's value), "port" (written
// by another port), "U" (writer not found). The engine's atomics (ldadd / ldset / ldclr) are plain read-modify-writes
// here: the ports run on one thread (I: the engine runs cull_cpu_shapes on several cores at once, so the order of
// the records between models is the cores' order).
#pragma once

#include <cstdint>

#include "port/cull_occluder.h"

namespace hr::port {

struct CcsM80Model;

/// A material's entry, [[model+0x38]+8] + 0x14·k (port: model_shape_flags_from_material 0x80518380 writes them; the
/// model's resource)
struct CcsMaterial {
    uint16_t h0e = 0;   // the material's pass flags: bit 1 a local light's caster (region F), bit 2 a local depth
                        // shadow caster (f_80521420 / f_80b96390 with a2 = 2), bit 5 [scene+0xb08]'s list
                        // (f_8051a860); h[[model+0x38]+0x2a] is their OR over the model (model_shape_pass_bits_build
                        // 0x8051fb90..0x8051fd78, C)
    uint8_t b10 = 0;    // bits 0..3 into the record's +0xe
};

/// [model+0x38]: the model's shape resource (port)
struct CcsModelRes {
    const CcsMaterial* q08 = nullptr;   // the materials (0x14 bytes each)
    uint16_t h2a = 0;                   // the OR of the materials' h+0xe (see CcsMaterial::h0e)
};

/// A shape, [[model+0x158] + 8·id] (port: the model's shapes)
struct CcsM80Shape {
    const CcsM80Model* q08 = nullptr;   // the shape's model (the record's +0xe reads [[shape+8]+0x38]+8)
    uint16_t h1a = 0;                // the material index
    uint16_t h1e = 0;                // bit 2 into the record's +0xe bit 4
};

/// A shape draw record (0x18 bytes in the engine), the entry of a record pool
struct CcsShapeRecord {
    uint64_t q00 = 0;                 // 0
    uint32_t w08 = 0;                 // 0xffffffff
    uint16_t h0c = 0;                 // the sub-index (the light's face, I) or 0 / [P+0x30]
    uint16_t h0e = 0;                 // b[mat+0x10] & 0xf | (h[shape+0x1e] bit 2) << 4 [| LOD nibble << 6]
    const CcsM80Shape* q10 = nullptr;    // the shape
};

/// A record pool: the records an atomic counter (the owner's) indexes; an index at or past the capacity writes
/// record 0
struct CcsRecordPool {
    uint32_t w08 = 0;                 // the capacity (compared unsigned)
    CcsShapeRecord* q10 = nullptr;    // the records
};

/// A record list: pointers to records (no capacity test in any writer here)
struct CcsRecordList {
    CcsShapeRecord** q20 = nullptr;   // the entries
    int32_t w2c = 0;                  // the count (the index is sign-extended)
};

/// [model+0x40] (port: the model's LOD tables, [model+0x40] + 0x100·view; hr/port/cull_types.h LodParams::q00)
struct CcsModel40 {
    uint8_t b64 = 0;   // bits 0..3: the LOD nibble (record +0xe bits 6..9) of the light lists and [scene+0xb08]'s
};

/// P = [[model+0x78]+0x18] (game logic / file: the model unit's parameters; hr/port/cull_types.h LodQ is the same
/// object)
struct CcsModelParam {
    int32_t w28 = -1;    // the local light's index (-1: none) (U: writer)
    float f2c = 0;       // f_8051b050 writes it (sign: L+0x5f8 bit 5 / bit 6)
    uint32_t w30 = 0;    // [scene+0xc18]'s records' +0xc
    uint32_t w88 = 0;    // flags: b+0x8a = bits 16..23 (bit 16: the sign of f2c into the light), b+0x8b = bits
                         // 24..31 (bit 27: the second local depth shadow [scene+0xcc0], bit 30: skip the casters'
                         // lists); f_8051b050 reads bits 6, 15, 16
    uint32_t w8c = 0;    // bit 0: f_80b96390's list
};

struct CcsModel78 {
    CcsModelParam* q18 = nullptr;
};

/// [model+0x80]: the model manager's second base ([[g_84c9e740]+0x1e0] + 8: vtable 0x84bab508, offset-to-top -8 at
/// 0x84bab4f8; C for the vtable, I that the object is the manager)
struct CcsModel80 {
    uint64_t vf10 = 0;   // [[obj]+0x10]: the guest code address of its vfunc +0x10 (0x8051a9a0 in the image)
};

/// The model (port: the model unit; fields read by region F and its callees)
struct CcsM80Model {
    uint64_t vf1f0 = 0;                     // [[model]+0x1f0]: the guest address of the shape getter
                                            // (model_shape_item_get 0x80517340 in the image)
    uint32_t w0c = 0;                       // (read by the caller after the region, 0x8009fffc)
    uint16_t h24 = 0;                       // the shape count
    const uint16_t* q30 = nullptr;          // the shape ids (h24)
    const CcsModelRes* q38 = nullptr;
    const CcsModel40* q40 = nullptr;
    const CcsModel78* q78 = nullptr;        // must be set: a null one faults at 0x8009fab8 (C)
    const CcsModel80* q80 = nullptr;
    const CcsM80Shape* const* q158 = nullptr;  // the shapes, by id (model_shape_item_get)
};

/// HOOK [[model]+0x1f0](model, id), the model's shape getter (a virtual call: blr at 0x800a2fdc, 0x80521498,
/// 0x80b96408, 0x8051a8c8; inlined only at 0x800a2cfc). Contract: the shape of id; the image's model_shape_item_get
/// 0x80517340 returns q158[(int32_t)id] (C, 3 instructions).
const CcsM80Shape* hook_model_shape_get(const CcsM80Model& model, uint32_t id);

// ---- the local depth shadow, sb = [scene+0xba8] or [scene+0xcc0] -------------------------------------------------

/// A local light L (game logic: the light; docs/graphics/shadows.md reads the same L+0x5f8 bits 5 / 6 into the
/// light block's +0x85c)
struct CcsLight {
    uint32_t w5f8 = 0;     // flags: read bits 1 (must be set), 4, 9 (must be clear); written: bit 2 (has casters this
                           // frame, set here, U: cleared by), bit 5 / bit 6 (P+0x2c > 0 / < 0)
    float f680[3] = {};    // the light's world AABB, minimum
    float f68c[3] = {};    // maximum
    float f7c0 = 0;        // must be != 0 (I: the intensity)
    float f7c8 = 0;        // must be != 0
};

/// [sb+0xa90] + 0x20·i: a light slot
struct CcsLdsLightSlot {
    CcsLight* q10 = nullptr;
};

/// [sb+0xb18] + 0x10·i: the light's record list
struct CcsLdsLightList {
    CcsRecordList* q08 = nullptr;
};

/// [sb+0xb00]: the local depth shadow's camera (game logic: U writer)
struct CcsLdsCamera {
    float f1f0[4][4] = {};   // +0x1f0..+0x22f: four planes (nx, ny, nz, d), a box is out when n·p + d > 0 for its
                             // nearest corner
    float f230[2][4] = {};   // +0x230..+0x24f: two more planes
    float f250[3] = {};      // +0x250..+0x258: the camera's AABB minimum
    float f25c[3] = {};      // +0x25c..+0x264: its maximum
};

/// sb, a LocalDepthShadow object (local_depth_shadow_ctor 0x80d05a10; game logic for the frame's lists)
struct CcsLds {
    uint32_t wa88 = 0;                    // the light slot count (compared unsigned)
    CcsLdsLightSlot* qa90 = nullptr;
    const CcsLdsCamera* qb00 = nullptr;
    const Occluder* qb08 = nullptr;       // the occluder f_8051b130 tests the light's box against
    uint32_t wb10 = 0;                    // the light list count (compared unsigned)
    CcsLdsLightList* qb18 = nullptr;
    CcsRecordList* qb28 = nullptr;        // the casters' list (f_80521420 / f_80b96390)
    int32_t wb30 = 0, wb34 = 0;           // the casters' model list: count, capacity
    const CcsM80Model** qb38 = nullptr;
    CcsRecordPool* qb40 = nullptr;        // the record pool of all the lists above
    int32_t wb48 = 0;                     // its counter (at most 0x2000 records, compared signed)
    uint8_t bbfc = 0, bbfd = 0, bbfe = 0, bbff = 0;   // the mode bytes (U: meaning)
    uint8_t bc0c = 0;                     // bit 0: enabled
    int32_t wc40 = 0, wc44 = 0;           // the light list: count, capacity
    const CcsLdsLightSlot** qc48 = nullptr;
    int32_t wc60 = 0;                     // the index into g_83ca34e0 (read ldrsw)
};

// ---- the scene's other two lists ---------------------------------------------------------------------------------

/// [scene+0xb08] (U: the object; f_8051a860 fills it)
struct CcsSceneB08 {
    uint32_t w08 = 0;                  // the record counter
    CcsRecordPool* q10 = nullptr;
    CcsRecordList* q18 = nullptr;
};

/// [scene+0xc18] (U: the object; region F fills it when h[[model+0x38]+0x2a] bit 3)
struct CcsSceneC18 {
    uint32_t w4c = 0;                  // the record counter
    CcsRecordPool* q50 = nullptr;
    CcsRecordList* q58 = nullptr;
};

/// The scene, [[g_84c9e740]+0x1e8] (in f_8051a9a0: [[g_84e5e258]+0x1e8]) (game logic)
struct CcsScene {
    CcsSceneB08* qb08 = nullptr;
    void* qb90 = nullptr;              // the object f_8051b050 takes (U: f[+0xc], f[+0x10] read)
    CcsLds* qba8 = nullptr;            // the local depth shadow (P+0x8b bit 3 clear)
    CcsSceneC18* qc18 = nullptr;
    CcsLds* qcc0 = nullptr;            // the second local depth shadow (P+0x8b bit 3 set)
};

}  // namespace hr::port
