// The `$parent` walk of the parameter objects (a composition); the overview is in env/param_walk.h.
#include "port/env/param_walk.h"

namespace hr::port::env {

const ParamNode* param_parent(const ParamNode* n, ParamType type) {
    if (n->has_parent == 0) return nullptr;                // C: 0x80839490 (ldr x8, [x0]; cbnz)
    const ParamLink* link = n->parent_link;                 // 0x808394a8
    if (!link) return nullptr;
    if (link->generation != n->parent_generation) return nullptr;   // 0x808394b0..0x808394bc
    if (!link->parent) return nullptr;                     // 0x808394c0
    return cast_param_object(link->parent, type);          // vfunc 0 (0x808394c8.., 0x831c8998)
}

const ParamNode* param_walk(const ParamNode* n, uint32_t own, ParamType type) {
    for (;;) {
        if (n->bytes[own] & 1) return n;                   // tbnz w8, #0: the field is this node's own
        const ParamNode* p = param_parent(n, type);
        if (!p) return n;                                  // no parent: the field of n
        n = p;
    }
}

}  // namespace hr::port::env
