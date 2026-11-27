// Verified against 0x831c3360 .. 0x831c3410, 0x831c2e70 .. 0x831c2f5c, 0x831c2f60 .. 0x831c2fbc by line on 2026-11-27: 0 deviations fixed
//   (0x831c33d8..0x831c3410 and 0x831c2f34..0x831c2f5c are the guard init of g_84ca99b8, behind the cast hook)
// The parameter node walk: a parameter object that does not hold a value of its own takes its parent's.
//
//   f_831c3360  0x831c3360..0x831c33f8  param_node_parent: the node's parent, through its weak link and a type cast
//   f_831c2e70  0x831c2e70..0x831c2f5c  param_node_static_offset: +0x54 of the first node up the chain with b+0x5a bit 0
//   f_831c2f60  0x831c2f60..0x831c2fbc  param_node_fovy_scale: +0x40 of the first node up the chain with b+0x5b bit 0
//
// Callers: f_836b82e0 (the instance LOD choice, hr/port/instance_lod.cpp) calls f_831c2e70 / f_831c2f60 and inlines
// the same walk for +0x50 / b+0x5d (0x836b87cc..0x836b8b6c); f_831c2e70 has 17 callers, f_831c2f60 11, f_831c3360 4.
// The node is the scene's ModelLodParam object ([[S+0xd50]+0x150], S the instance LOD's owner). Names of the values
// (C for the reads, I for the names): +0x40 FovyScaleForNoraml, +0x50 MaxLevelDistScale, +0x54 StaticOffset
// (docs/graphics/foliage.md, "Recipe: the spruce trees' crowns").
//
// Fields read (owner: game logic, the parameter object the scene holds):
//   node+0x10  q   the parent link's object pointer (non-zero: a parent)
//   node+0x18  q   the parent link's control block C
//   node+0x20  w   the link's generation (must equal w[C+0xc])
//   node+0x40  f   FovyScaleForNoraml (I)
//   node+0x50  f   MaxLevelDistScale (I)
//   node+0x54  f   StaticOffset (I)
//   node+0x5a  b   bit 0: +0x54 is the node's own
//   node+0x5b  b   bit 0: +0x40 is the node's own
//   node+0x5d  b   bit 0: +0x50 is the node's own
//   C+0x0      q   the parent object (non-zero: alive)
//   C+0xc      w   the parent's generation
#pragma once

#include <cstdint>

namespace hr::port {

struct ParamNode;

/// The weak link's control block (C above)
struct ParamNodeLink {
    const void* q00_object = nullptr;   // the parent, as the object its vfunc 0 casts
    uint32_t w0c_generation = 0;
};

/// A ModelLodParam node (the fields the walk and the LOD choice read)
struct ParamNode {
    uint64_t q10 = 0;                         // non-zero: the node has a parent link
    const ParamNodeLink* q18 = nullptr;
    uint32_t w20 = 0;                         // the link's generation
    float f40 = 0;                            // FovyScaleForNoraml (I)
    float f50 = 0;                            // MaxLevelDistScale (I)
    float f54 = 0;                            // StaticOffset (I)
    uint8_t b5a = 0, b5b = 0, b5d = 0;        // bit 0: +0x54 / +0x40 / +0x50 set on this node
};

/// The guarded static the walk passes to the cast: g_84ca99b8, which the first caller sets to g_84c9dbd8 + 0x10 (the
/// parameter type's id) under the guard g_84ca99c0. Opaque to the port: the cast hook receives it.
struct ParamTypeId {
    const void* g_84ca99b8 = nullptr;
};

/// HOOK (virtual, the parent object's vfunc 0, called as (object, &g_84ca99b8)): the object as a parameter node of
/// the type the id names, or null when it is not one. Defined by the integration.
const ParamNode* hook_param_object_cast(const void* object, const ParamTypeId& type);

/// f_831c3360 (called with node + 0x10): the node's parent or null
const ParamNode* param_node_parent(const ParamNode* node, const ParamTypeId& type);

/// f_831c2e70: &f[node'+0x54] of the first node up the chain (from node) whose b+0x5a bit 0 is set, else the last node
const float* param_node_static_offset(const ParamNode* node, const ParamTypeId& type);

/// f_831c2f60: &f[node'+0x40] of the first node up the chain (from node) whose b+0x5b bit 0 is set, else the last node
const float* param_node_fovy_scale(const ParamNode* node, const ParamTypeId& type);

}  // namespace hr::port
