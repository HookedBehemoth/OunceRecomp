// Verified against 0x831c3360 .. 0x831c3410, 0x831c2e70 .. 0x831c2f5c, 0x831c2f60 .. 0x831c2fbc by line on 2026-11-27:
//   0 deviations fixed (on the literal form, hr/port/param_node.cpp; this file is its readability pass, object code
//   identical: work/handover/tools/port_neutral.py)
//
// Translation unit: 0x831c2e70..0x831c3410 (model_param_inherited_f54, model_param_inherited_f40 and, 11 small
// functions later, model_param_node_parent; the functions between are other getters of the same pattern). Likely
// original unit (I): the parameter-object base class (a reflected parameter set with per-value "own" bits).
//
// Inherited parameter values. A parameter object (here the scene's ModelLodParam) need not hold every value itself:
// a value whose "own" bit is clear comes from the first ancestor that sets it. The parent is reached through a weak
// link (a control block with a generation counter) and a type-checked cast, so a dead or foreign parent ends the walk
// and the last node reached supplies the value.
//
// Callers: the instance LOD choice (lod/instance_lod.cpp) calls the two getters and inlines the same walk for
// MaxLevelDistScale; model_param_inherited_f54 has 17 callers, model_param_inherited_f40 11, model_param_node_parent 4.
// The value names come from the parameter's reflection (docs/graphics/foliage.md, "Recipe: the spruce trees' crowns");
// that they are these fields is inferred from their use.
#pragma once

#include <cstdint>

namespace hr::port::param {

/// The weak link's control block
struct ParamNodeLink {
    const void* object = nullptr;   // +0x00: the parent, as the object whose vfunc 0 casts it; null when dead
    uint32_t generation = 0;        // +0x0c: must equal the node's link_generation
};

/// A parameter node (game logic: the parameter object the scene holds). Only the fields the walk and the LOD
/// choice read.
/// The bit of a ParamNode::own_* byte that says the value is the node's own (else it is inherited)
constexpr uint8_t kOwnValue = 1u << 0;

struct ParamNode {
    uint64_t has_parent = 0;                   // +0x10: non-zero when the node has a parent link
    const ParamNodeLink* parent_link = nullptr;// +0x18
    uint32_t link_generation = 0;              // +0x20
    float fovy_scale = 0;                      // +0x40: FovyScaleForNoraml
    float max_level_dist_scale = 0;            // +0x50: MaxLevelDistScale
    float static_offset = 0;                   // +0x54: StaticOffset
    uint8_t own_static_offset = 0;             // +0x5a: kOwnValue when static_offset is this node's own
    uint8_t own_fovy_scale = 0;                // +0x5b: kOwnValue, for fovy_scale
    uint8_t own_max_level_dist_scale = 0;      // +0x5d: kOwnValue, for max_level_dist_scale
};

/// The parameter type's id the cast checks against: g_84ca99b8, which the first caller sets to g_84c9dbd8 + 0x10
/// under the guard g_84ca99c0. Opaque here; the cast receives it.
struct ParamTypeId {
    const void* id = nullptr;
};

/// The parent object's vfunc 0, called as (object, &g_84ca99b8): the object as a parameter node of the given type,
/// or null when it is not one. Provided by the integration.
const ParamNode* cast_param_object(const void* object, const ParamTypeId& type);

/// model_param_node_parent 0x831c3360: the node's live parent of the same type, or null.
const ParamNode* parent_node(const ParamNode* node, const ParamTypeId& type);

/// model_param_inherited_f54 0x831c2e70: the StaticOffset that applies to the node (its own, the first ancestor's
/// that sets it, or the last node's reached).
const float* inherited_static_offset(const ParamNode* node, const ParamTypeId& type);

/// model_param_inherited_f40 0x831c2f60: the FovyScaleForNoraml that applies to the node (recursive form of the
/// same walk).
const float* inherited_fovy_scale(const ParamNode* node, const ParamTypeId& type);

}  // namespace hr::port::param
