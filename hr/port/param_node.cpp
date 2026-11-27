// Verified against 0x831c3360 .. 0x831c3410, 0x831c2e70 .. 0x831c2f5c, 0x831c2f60 .. 0x831c2fbc by line on 2026-11-27: 0 deviations fixed
// The parameter node walk (header: hr/port/param_node.h)
#include "port/param_node.h"

namespace hr::port {

// f_831c3360 0x831c3360..0x831c33f8 (x0 = node + 0x10, so [x0] / [x0+8] / [x0+0x10] are node+0x10 / +0x18 / +0x20)
const ParamNode* param_node_parent(const ParamNode* node, const ParamTypeId& type) {
    if (node->q10 == 0) return nullptr;                                   // 0x831c3364
    const ParamNodeLink* link = node->q18;
    if (!link) return nullptr;                                            // 0x831c3374
    if (link->w0c_generation != node->w20) return nullptr;                // 0x831c3384
    const void* object = link->q00_object;
    if (!object) return nullptr;                                          // 0x831c338c
    // (0x831c33a4..0x831c33d4: the guarded init of g_84ca99b8, then the tail call [[object]](object, &g_84ca99b8))
    return hook_param_object_cast(object, type);
}

// f_831c2e70 0x831c2e70..0x831c2f5c
const float* param_node_static_offset(const ParamNode* node, const ParamTypeId& type) {
    if (node->b5a & 1) return &node->f54;                                 // 0x831c2e74
    for (;;) {                                                            // B2 0x831c2ea8
        if (node->q10 == 0) break;
        const ParamNodeLink* link = node->q18;
        if (!link) break;
        if (link->w0c_generation != node->w20) break;
        const void* object = link->q00_object;
        if (!object) break;
        const ParamNode* parent = hook_param_object_cast(object, type);   // 0x831c2f08
        if (!parent) break;                                               // 0x831c2f20: the node stays
        node = parent;
        if (node->b5a & 1) break;                                         // 0x831c2f2c
    }
    return &node->f54;                                                    // 0x831c2ee0
}

// f_831c2f60 0x831c2f60..0x831c2fbc
const float* param_node_fovy_scale(const ParamNode* node, const ParamTypeId& type) {
    if (node->b5b & 1) return &node->f40;                                 // 0x831c2f64
    const ParamNode* parent = param_node_parent(node, type);              // 0x831c2f88
    const float* r = parent ? param_node_fovy_scale(parent, type) : nullptr;   // 0x831c2f98
    return parent == nullptr ? &node->f40 : r;                            // 0x831c2fac
}

}  // namespace hr::port
