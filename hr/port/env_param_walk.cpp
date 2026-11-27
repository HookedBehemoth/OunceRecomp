#include "port/env_param_walk.h"

namespace hr::port {

const EnvParamNode* env_param_parent(const EnvParamNode* n, EnvParamType type) {
    if (n->q10 == 0) return nullptr;                 // C: 0x80839490 (ldr x8, [x0]; cbnz)
    const EnvParamLink* c = n->q18;                  // 0x808394a8
    if (!c) return nullptr;
    if (c->w0c != n->w20) return nullptr;            // 0x808394b0..0x808394bc
    if (!c->q00) return nullptr;                     // 0x808394c0
    return hook_env_param_cast(c->q00, type);        // vfunc 0 (0x808394c8.., 0x831c8998)
}

const EnvParamNode* env_param_walk(const EnvParamNode* n, uint32_t own, EnvParamType type) {
    for (;;) {
        if (n->u8(own) & 1) return n;                // tbnz w8, #0
        const EnvParamNode* p = env_param_parent(n, type);
        if (!p) return n;                            // the cast's null (cbnz x0 → loop, else the field of n)
        n = p;
    }
}

}  // namespace hr::port
