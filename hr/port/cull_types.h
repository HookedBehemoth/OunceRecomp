// The plain-struct inputs of the per-view instance cull (hr/port/cull_instances_view.cpp) and the instance LOD choice
// (hr/port/instance_lod.cpp). Fields are named by their engine offset; a known role is in the comment. Pointers between
// the structs stand for the engine's pointers; the ports never read engine memory.
//
// Owners: "game logic" (written by the game's update, comes from a capture), "file" (a file's value), "port" (written
// by another port), "U" (writer not found).
#pragma once

#include <cstdint>

#include "port/param_node.h"

namespace hr::port {

// ---- the instance LOD choice's owner S ([model+0x88], the scene; docs/graphics/foliage.md) -----------------------

/// [S+0]: the owner's vtable (the two slots f_836b82e0 compares with g_84caa3e0 / g_84caa3e8)
struct LodOwnerVtbl {
    uint64_t vf00 = 0;   // guest code address of vfunc 0 (the scene's: 0x831f48b0)
    uint64_t vf08 = 0;   // guest code address of vfunc 1 (the scene's: 0x831f4d80)
};

/// [S+0xd50] (game logic)
struct LodOwnerD50 {
    const ParamNode* q150 = nullptr;   // the ModelLodParam node (hr/port/param_node.h)
};

/// S (game logic; values the scene's update writes, U for most writers)
struct LodOwner {
    const LodOwnerVtbl* q00 = nullptr;
    const LodOwnerD50* qd50 = nullptr;
    float fd84 = 0, fd88 = 0, fd8c = 0, fd90 = 0;   // the distance rule's offset, fovy, limit L, start scale
    uint64_t qe20 = 0;                              // bit 22: the screen-size rule
    uint32_t we30 = 0;                              // bit 3: keep the start LOD
    uint8_t be36 = 0;                               // bits 4..7: kind 3 / 0 / 1 / 2 forced to LOD n
    float f1510 = 0, f1514 = 0;                     // the screen height H, the scale
    float f1518[4] = {};                            // per-kind K (kind < 4)
};

// ---- the model unit U and its LOD parameters Q ([[U+0x78]+0x18]) --------------------------------------------------

/// Q (owner: model_instance_setup and the unit's files; docs/graphics/foliage.md)
struct LodQ {
    int32_t w38 = 0;          // the raised start LOD (read when b+0x3c == 1)
    uint8_t b3c = 0;
    float f40 = 0;            // the start coefficient
    float f44 = 0;            // the max-level scale
    float f48[15] = {};       // the per-LOD max deviation (index k < 15, else 0); Q+0x48..+0x83
    uint8_t b84 = 0xff;       // read signed: -1 none, else the forced LOD
    uint8_t b87 = 0;          // the kind
    uint32_t w88 = 0;         // flags: bit 22 (b+0x8a bit 6) the cube-map LOD, bit 23 (b+0x8a bit 7) 1080 lines,
                              // bit 24 (b+0x8b bit 0) the fovy timeline
};

struct ModelUnit78 {
    const LodQ* q18 = nullptr;
};

/// U (port / game logic: the model unit)
struct ModelUnit {
    const ModelUnit78* q78 = nullptr;
};

// ---- the unit's resource readiness ([[I+0x18]+0x68]) ---------------------------------------------------------------

/// A resource's load state (game logic: the resource loader)
struct ResLoadState {
    uint8_t b04 = 0;          // read signed (bit 7) and & 0x10
    uint8_t b0e = 0;          // bit 7
    uint32_t w10 = 0;         // the state: 7, 8, 0xe
    uint64_t q30 = 0;
    uint8_t bdb = 0;          // 1, 6, else
    uint8_t b163 = 0;
};

/// One of the handle's dependencies (0x28 bytes each in the engine)
struct ResEntry {
    uint8_t b00 = 0;          // bit 1: a dependency to test; bit 3: has a state
    const ResLoadState* q08 = nullptr;
    uint32_t w10 = 0;
    uint64_t q18 = 0;
};

/// The model resource handle
struct ResHandle {
    const ModelUnit* q00 = nullptr;   // the unit U
    uint8_t b08 = 0;                  // bit 1, bit 3 as ResEntry::b00
    const ResLoadState* q10 = nullptr;
    uint32_t w18 = 0;
    uint64_t q20 = 0;
    int32_t w30 = 0;                  // the dependency count (read ldrsw)
    const ResEntry* q38 = nullptr;    // w30 dependencies
};

struct ResA0 {
    const uint8_t* qa0 = nullptr;     // b[[A+0xa0]] != 0: loaded
};

struct ResSlot {
    const ResA0* q00 = nullptr;
    const ResHandle* q08 = nullptr;
    uint32_t w3c = 0;                 // (ldapr) bit 16: ready
};

struct Instance18 {
    const ResSlot* q68 = nullptr;
};

// ---- the instance I (an entry of the model's instance set [[model+0x48]+0x10]) ------------------------------------

struct InstanceViewRecord;

/// I (port: the placement / instance set; game logic: the view mask and flags)
struct Instance {
    InstanceViewRecord* q08 = nullptr;   // the per-view records, 0x40 bytes each in the engine: q08[view]
    uint64_t q10 = 0;                    // copied to the visible entry +0
    const Instance18* q18 = nullptr;
    const float* q28 = nullptr;          // the bounding sphere (x, y, z, r) in world space
    uint32_t w6c = 0;                    // the per-view LOD nibbles (f_835b2190 writes)
    uint32_t w70 = 0;                    // bit view: the instance is in the view
    uint32_t w80 = 0;                    // copied to the visible entry +0x20
    uint16_t h84 = 0;
    uint16_t h86 = 0;                    // bit 0 draw, 3 the context flag, 5 LOD changed (f_835b2190 sets), 6 has
                                         // records, 9 the entry +8 is q90
    uint16_t h88 = 0;
    uint64_t q90 = 0;
};

/// rec = [I+8] + 0x40·view (the record f_836b82e0 takes as a0)
struct InstanceViewRecord {
    const uint8_t* q00 = nullptr;   // the LOD source: &b14 (the computed LOD) or a forced LOD byte
    uint32_t w08 = 0;               // the visibility mask (bit 0 the view, 5..8 the cascades)
    float f0c = 0;                  // the screen size p
    float f10 = 0;                  // the view depth z
    uint8_t b14 = 0;                // the LOD
    uint8_t b15 = 0;                // P+0x24 as a byte
    uint8_t b16 = 0;                // bit 0: keep b14
    uint64_t q18 = 0;               // copied to the visible entry +0x10 (U: writer)
    uint32_t w28 = 0;               // copied to the visible entry +0x18 (U: writer)
};

// ---- the camera record C ([V + 0x18 + 8·b[[model+0x38]+0x22]]) ------------------------------------------------------

/// C (game logic: the view's camera; cull_view_setup)
struct CameraRecord {
    float f08[4][4] = {};   // C+0x08..+0x47: the 4 side planes (nx, ny, nz, d) in view space
    float fa8[3][4] = {};   // C+0xa8..+0xd7: the view matrix rows
    float f1c8 = 0;         // the near distance
    float f1e0 = 0;         // 1 / tan(fovy / 2)
};

// ---- P, the LOD parameters cull_instances_view builds on its stack (sp+0x58) ---------------------------------------

struct LodParams {
    const uint8_t* q00 = nullptr;      // T: the model's LOD table for the view, [model+0x40] + 0x100·view (0x100 bytes;
                                       // the dead size-table branch reads T+8+4j for j up to n)
    const CameraRecord* q08 = nullptr; // C
    const float* q10 = nullptr;        // the sphere the record was tested with (x, y, z, r)
    const LodOwner* q18 = nullptr;     // S = [model+0x88]
    uint32_t w20 = 0;                  // the view index h[V+0]
    uint32_t w24 = 0;                  // the occluder test's bits 1..2
    int32_t w28 = 0;                   // the minimum LOD b[ctx+0x2c]
    int32_t w2c = 0;                   // n, the LOD count
    float f30 = 0;                     // f[V+8]
    const void* q38 = nullptr;         // w40 != 0: the Instance; w40 == 0: the ModelUnit
    uint32_t w40 = 0;
};

/// The globals f_836b82e0 reads (game logic / the system)
struct LodGlobals {
    uint8_t g_84ea2cd0 = 1;            // gfx_system_init sets 1 (0x831de518)
    uint64_t g_84caa3e0 = 0;           // the scene's vfunc 0 address (0x831f48b0 in the image)
    uint64_t g_84caa3e8 = 0;           // the scene's vfunc 1 address (0x831f4d80 in the image)
    uint64_t range_q98 = 0;            // [[g_84ca34c0]+0x98]: the loader thread range's low end
    uint64_t range_qa0 = 0;            // [[g_84ca34c0]+0xa0]: its high end
    uint32_t tls_slot = 0;             // [[g_84cb4890]+0x48]
    ParamTypeId param_type;            // g_84ca99b8
};

}  // namespace hr::port
