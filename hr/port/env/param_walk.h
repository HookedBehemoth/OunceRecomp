// Verified against 0x831c8970 .. 0x831c8ab0, 0x80839480 .. 0x80839530, 0x80839630 .. 0x80839660, 0x80494300 ..
//   0x80494360, 0x80499730 .. 0x80499790, 0x804946a0 .. 0x80494700 and the other 19 getters' first blocks by line on
//   2026-11-27: 0 deviations fixed (each getter: own byte bit 0, else the parent through f_831c8a10 / f_80839480, the
//   own offsets checked; the groups iteration checked against the four loops' selection blocks) (on the literal form,
//   hr/port/env_param_walk.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// A composition: the `$parent` walk of the gsys parameter objects, as the environment update and its getters run
// it. It is not one engine function but the same steps in several places:
//   the getters next to the update: f_80494300 0x80494300..0x80494360, scene_env_param_handle_list 0x804946a0..
//     0x80494700, scene_env_param_node_list 0x80499730..0x80499790 and 20 more (EnvParamOwn in env/types.h), each
//     `own(N) ? N + field : parent(N) ? getter(parent) : N + field` (23 instructions);
//   the walks inlined in scene_env_procedural_update 0x80494700 (e.g. 0x80494cfc..0x80494d2c + 0x80497520);
//   the parent functions, far from the update (other units): f_80839480 0x80839480..0x8083952c (type kStageParam,
//     3.6 MiB on) with its link check f_80839630 0x80839630..0x80839660; f_831c8970 0x831c8970..0x831c8a0c (type
//     kEnvParam, called with node + 0x10, 45 MiB on) and f_831c8a10 (the same body).
// Likely original unit (I): the gsys parameter object's parent accessor (a template over the parameter class), which
// each caller's unit instantiates.
//
// Fields read (owner: game logic, the parameter objects): the node's own byte (bit 0), +0x10, +0x18 -> the control
// block (+0, +0xc), +0x20.
#pragma once

#include <cstdint>

#include "port/env/types.h"

namespace hr::port::env {

/// The node's parent: present when the node has a link, the link's control block is set, the block's generation is
/// the node's, and the block's object is set and casts to the type; null otherwise. (f_80839480 0x80839490..
/// 0x808394c4; f_831c8970 through f_80839630)
const ParamNode* param_parent(const ParamNode* n, ParamType type);

/// The walk: from n up the parents while n's own byte (at the offset `own`) has bit 0 clear and a parent exists;
/// the node it stops at holds the value. A getter reads its field there.
const ParamNode* param_walk(const ParamNode* n, uint32_t own, ParamType type);

/// scene_env_param_node_list 0x80499730: P's entry list (the walked node's +0x48 group)
inline const ParamGroup* env_param_entries(const ParamNode* n) {
    return &param_walk(n, EnvParamOwn::kEntries, ParamType::kEnvParam)->entries;
}

/// scene_env_param_handle_list 0x804946a0: a stage node's child list (+0x200, type kStageParam)
inline const ParamGroup* stage_param_children(const ParamNode* n) {
    return &param_walk(n, StageOwn::kChildren, ParamType::kStageParam)->children;
}

/// The group iteration the four entry loops share (C: 0x80494d4c..0x80494d80, 0x80494ec4..0x80494f04, 0x80495afc..
/// 0x80495b0c, 0x804975f4..0x80497620): count the groups by their next links; start at the last; after a group take
/// the previous one (found again from the head); skip empty groups; stop before the head's predecessor. Calls
/// fn(group) in that order.
template <class F>
void param_groups_last_to_first(const ParamGroup* head, F&& fn) {
    int32_t n = 0;
    for (const ParamGroup* g = head; g; g = g->next) ++n;  // 0x80494d54: counts from head (n >= 1)
    for (int32_t k = n - 1; k >= 0; --k) {
        const ParamGroup* g = head;
        for (int32_t i = 0; i < k && g; ++i) g = g->next;
        if (!g) return;                                     // 0x80495b04: cannot happen with the count
        if (g->count == 0) continue;                        // 0x80494eec / 0x80497610
        fn(g);
    }
}

}  // namespace hr::port::env
