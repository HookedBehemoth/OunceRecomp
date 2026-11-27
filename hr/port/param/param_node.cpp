// Inherited parameter values; the overview is in param/param_node.h.
#include "port/param/param_node.h"

namespace hr::port::param {

// 0x831c3360..0x831c33f8 (called with node + 0x10, so its [x0] / [x0+8] / [x0+0x10] are node+0x10 / +0x18 / +0x20)
const ParamNode* parent_node(const ParamNode* node, const ParamTypeId& type) {
    if (node->has_parent == 0) return nullptr;                                // 0x831c3364
    const ParamNodeLink* link = node->parent_link;
    if (!link) return nullptr;                                                // 0x831c3374
    if (link->generation != node->link_generation) return nullptr;            // 0x831c3384: a stale link
    const void* object = link->object;
    if (!object) return nullptr;                                              // 0x831c338c: the parent is gone
    // (0x831c33a4..0x831c33d4: the guarded init of g_84ca99b8, then the tail call [[object]](object, &g_84ca99b8))
    return cast_param_object(object, type);
}

// 0x831c2e70..0x831c2f5c: the walk is inlined here as a loop
const float* inherited_static_offset(const ParamNode* node, const ParamTypeId& type) {
    if (node->own_static_offset & kOwnValue) return &node->static_offset;             // 0x831c2e74
    for (;;) {                                                                // 0x831c2ea8
        if (node->has_parent == 0) break;
        const ParamNodeLink* link = node->parent_link;
        if (!link) break;
        if (link->generation != node->link_generation) break;
        const void* object = link->object;
        if (!object) break;
        const ParamNode* parent = cast_param_object(object, type);            // 0x831c2f08
        if (!parent) break;                                                   // 0x831c2f20: the node stays
        node = parent;
        if (node->own_static_offset & kOwnValue) break;                               // 0x831c2f2c
    }
    return &node->static_offset;                                              // 0x831c2ee0
}

// 0x831c2f60..0x831c2fbc: the same walk, recursive
const float* inherited_fovy_scale(const ParamNode* node, const ParamTypeId& type) {
    if (node->own_fovy_scale & kOwnValue) return &node->fovy_scale;                   // 0x831c2f64
    const ParamNode* parent = parent_node(node, type);                        // 0x831c2f88
    const float* r = parent ? inherited_fovy_scale(parent, type) : nullptr;   // 0x831c2f98
    return parent == nullptr ? &node->fovy_scale : r;                         // 0x831c2fac
}

}  // namespace hr::port::param
