// Verified against 0x831c8970 .. 0x831c8ab0, 0x80839480 .. 0x80839530, 0x80839630 .. 0x80839660, 0x80494300 .. 0x80494360, 0x80499730 .. 0x80499790, 0x804946a0 .. 0x80494700 and the other 19 getters' first blocks by line on 2026-11-27: 0 deviations fixed
//   (each getter: own byte bit 0, else the parent through f_831c8a10 / f_80839480, the own offsets in the table
//   below checked; the groups iteration checked against the four loops' selection blocks)
// The parameter node walk of scene_env_procedural_update and its getters.
//
//   f_831c8970  0x831c8970..0x831c8a0c  parent (type g_84ca99e0), called with node + 0x10
//   f_831c8a10                          parent (type g_84ca99e0), the same body (I: the getters' second parent fn)
//   f_80839480  0x80839480..0x8083952c  parent (type g_84c9e838), called with node + 0x10
//   f_80839630                          the link check f_831c8970 calls (C: 0x831c8980)
//   the inlined walks of 0x80494700 (e.g. 0x80494cfc..0x80494d2c + 0x80497520, 0x80494db0.. + 0x8049586c): the same
//   steps with the type g_84ca99f0 / g_84ca99b8 (all three statics = g_84c9dbd8 + 0x10)
//
// The getters (each `own(N, byte) ? N + field : parent(N) ? getter(parent) : N + field`, C: f_80499730
// 0x80499730..0x80499784, the others by the same 23-instruction body):
//   f_80494300 b1b0 → +0x134    f_80499730 b1bc → +0x48 (the list head)    f_804946a0 b3aa → +0x200 (type e838)
//   f_80499790 b1b3 → +0xa4     f_804997f0 b1b6 → +0xe0     f_80499850 b1b7 → +0xdc     f_804998b0 b1d2 → +0x180
//   f_80499910 b1ea → +0x174    f_80499970 b1ec → +0x128    f_804999d0 b1ed → +0x124    f_80499a30 b1ee → +0x12c
//   f_80499a90 b1ef → +0x120    f_80499af0 b1db → +0x19c    f_80499b50 b1dc → +0xa0     f_804942a0 b1e6 → +0x168
//   f_80499bb0 b1e7 → +0x164    f_80494240 b1e8 → +0x16c    f_80499c10 b1e9 → +0x160    f_8049aed0 b1b9 → +0xbc
//   f_8049a730 b1b8 → +0xc8     f_8049af90 b1ba → +0xd8     f_8049af30 b1bb → +0xcc
//   (labels: gfx_msep_shadow_offset_viewz_scale = f_80499910, gfx_msep_static_shadow_end_dist = f_80499af0,
//   gfx_msep_bake_shadow_start_dist = f_80499b50)
//
// Fields read (owner: game logic, the parameter objects): node b+own (bit 0), q+0x10, q+0x18 → C (q+0, w+0xc), w+0x20.
#pragma once

#include <cstdint>

#include "port/env_types.h"

namespace hr::port {

/// parent(node): q10 non-zero, the link block set, its generation equal to w20, its object set, then the cast;
/// null otherwise (C: f_80839480 0x80839490..0x808394c4, f_831c8970 through f_80839630)
const EnvParamNode* env_param_parent(const EnvParamNode* n, EnvParamType type);

/// The walk: from n, up the parents while b[own] bit 0 is clear and a parent exists; the last node
const EnvParamNode* env_param_walk(const EnvParamNode* n, uint32_t own, EnvParamType type);

/// A getter: walk then the field's float
inline float env_param_f(const EnvParamNode* n, uint32_t own, uint32_t field, EnvParamType type = EnvParamType::Dbd8) {
    return env_param_walk(n, own, type)->f(field);
}

/// f_80499730: the node list (the walked node's +0x48 group)
inline const EnvParamGroup* env_param_list_48(const EnvParamNode* n) {
    return &env_param_walk(n, 0x1bc, EnvParamType::Dbd8)->g48;
}

/// f_804946a0: the handle node's list (+0x200, type e838)
inline const EnvParamGroup* env_param_list_200(const EnvParamNode* n) {
    return &env_param_walk(n, 0x3aa, EnvParamType::E848)->g200;
}

/// The group iteration the four node loops share (C: 0x80494d4c..0x80494d80, 0x80494ec4..0x80494f04,
/// 0x80495afc..0x80495b0c, 0x804975f4..0x80497620): count the groups by +0x18; start at the last; after a group,
/// the previous one (found again from the head); empty groups are skipped; stop before the head's predecessor.
/// Returns the groups in visiting order through fn(group).
template <class F>
void env_param_groups_last_to_first(const EnvParamGroup* head, F&& fn) {
    int32_t n = 0;
    for (const EnvParamGroup* g = head; g; g = g->q18) ++n;  // 0x80494d54: counts from head (n >= 1)
    for (int32_t k = n - 1; k >= 0; --k) {
        const EnvParamGroup* g = head;
        for (int32_t i = 0; i < k && g; ++i) g = g->q18;
        if (!g) return;                                       // 0x80495b04: cannot happen with the count
        if (g->w08 == 0) continue;                            // 0x80494eec / 0x80497610
        fn(g);
    }
}

}  // namespace hr::port
