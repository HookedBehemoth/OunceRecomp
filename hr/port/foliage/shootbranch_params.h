// Verified against vegetation_shootbranch_params 0x80cabe50..0x80cad9c8 (whole) by line on 2026-11-27: 0 deviations
// fixed. The inline node-tree probe (0x80cabfa4..0x80cac1ec) is vegetation_shootbranch_id_lookup's code on the map
// mgr+0x940 (slots +0x940, capacity +0x94c) with the result's sign cleared (C); the ShapeParamExtra probe
// (0x80cabf08..0x80cabf98) is param_id_map_find on mgr+0xa60, then j >= 0 (tbnz), j < (int32_t)[mgr+0xa80] (b.le), the
// handle [mgr+0xa88][j] (C). Unicorn test tests/shootbranch_params: 300 cases (about 10000 records) on seeds 1..3,
// 0 differ; it computes node_tree_value and the extra's j with those ported lookups.
// (I) The LowTree member type indexes kElementStrides (0x50 bytes, types 0..19); the engine reads past the table
// (g_83f49260) for types >= 20, the port does not model that.
//
// vegetation_shootbranch_params(mgr, log) (from vegetation_shoot_param_pack 0x80cb14e0): for each ShootBranch
// parameter id i < [mgr+0x828] (i <= 0x7f) whose handle [mgr+0x848][i] (i < (int32_t)[mgr+0x840]) and its +0x150
// resource are set, writes the 0x30-byte UboShootBranchParam record i at [mgr+0xc0] + member 0 + i * 0x30 (bytes
// +0x00..+0x23; +0x24..+0x2f are not written) and the SsboVegeBehaviour_LowTree word (mgr+0x610, member 0, at
// i * stride * 4): byte +0xaf (own +0xb7) | byte +0xac (own +0xb8) << 1. Then the mapped-range flush of mgr+0x610's
// current copy when its pool's flags have bit 2 (a hook, not reproduced). The block mgr+0xa8 is not flushed here.
//
// The record (fields read through the parameter walk tex_params.h res_param_*, with the ShootBranch cast; "u(x)" is
// param_unit_byte):
//   +0x00 h  the node tree value (the name f_82c12dc0(res) looked up in mgr+0x940: found -> v & ~(v >> 31), else 0)
//   +0x02 b  flags: +0xb6 (own +0xcd) | +0xb0 (+0xce) << 1 | +0xb5 (+0xba) << 2 | +0xb1 (+0xbe) << 3 | +0xb2 (+0xbd)
//            << 5 | +0xb4 (+0xbc) << 6 | +0xae (+0xb9) << 7 (full bytes, or'd as words); bit 4 set when the ShootLeaf
//            resource exists and its byte +0x111 (own +0x167, the ShootLeaf cast) is 1, else cleared
//   +0x03 b  u([f_81039000(res)] * 0.25)          +0x04 b  u(+0xa8 (own +0xc3) * 0.25)
//   +0x05 b  u(+0x7c (+0xc4) * 0.25)              +0x06 b  u(+0x94 (+0xc5) * 10)
//   +0x07 b  u(fma(+0x78 (+0xca), 0.5, 0.5))      +0x08 b  u(+0x98 (+0xcb) * 0.25)
//   +0x09 b  the texture id byte ([f_80cb21f0(mgr+0x6a0, [f_82c12e20(res)])] or 0)
//   +0x0a b  u(+0x80 (+0xc7) * 0.25)              +0x0b b  u(+0x84 (+0xc8) * 0.25)
//   +0x0c h  the ShootLeaf id: vegetation_shootleaf_id_lookup(mgr+0x880, the first element's name of
//            f_80cb3870(res)) & ~(sign), or 0 when that list's count (f_8048f450) is < 1
//   +0x0e b  u(+0x88 (+0xc6))                     +0x0f b  u(+0x90 (+0xc9) / +0x94 (+0xc5))
//   +0x10..+0x1c  the ShapeParamExtra words (key [mgr+0x838][i < [mgr+0x830] ? i : 0] in the map mgr+0xa60, value j,
//            0 <= j < [mgr+0xa80], handle [mgr+0xa88][j] with +0x150 set: f_82c106f0(res'), f_82c10750(res') +0 /
//            +4 / +8), else {1.0, 0, 1.0, 0}
//   +0x20 f  +0x8c (own +0xc2): min(v, 0.7) (fcsel gt), 0 when v < 0 (fcsel mi)
// The ShootLeaf resource: [mgr+0x8a8][id] when id < (int32_t)[mgr+0x8a0], the handle and its +0x150 set.
//
// Game state as inputs (ShootBranchSource): the name lookups and their maps, the ShootLeaf id lookup, f_80cb21f0,
// f_81039000, f_82c106f0 / f_82c10750. Not reproduced: the handles' reference counts and release queue, the logs
// (log & 1), the block objects' +0x28 calls (results unused), the LowTree flush.
#pragma once

#include <cstdint>
#include <vector>

#include "port/foliage/shoot_params.h"
#include "port/foliage/task_block_fill.h"
#include "port/foliage/tex_params.h"

namespace hr::port::foliage {

struct ShootBranchSource {
    bool present = false;                 // the handle [mgr+0x848][i] and its +0x150 resource are set
    const ResParamNode* res = nullptr;    // the +0x150 resource (the ShootBranch cast's walk)
    int32_t node_tree_value = 0;          // vegetation_param_id_lookup(the map mgr+0x940, f_82c12dc0(res)'s name)
    int32_t leaf_lookup = 0;              // vegetation_shootleaf_id_lookup's result, or 0 when the list is empty
    uint32_t tex_id = 0;                  // [f_80cb21f0(mgr+0x6a0, name)] or 0 when null
    float f_81039000 = 0;                 // [f_81039000(res)]
    ShapeExtraSource extra;               // the ShapeParamExtra handle (present: found and its +0x150 set)
};

struct ShootBranchInputs {
    uint32_t count = 0;                           // [mgr+0x828]
    std::vector<ShootBranchSource> branches;      // by id: [mgr+0x848] (size max(0, (int32_t)[mgr+0x840]))
    /// The ShootLeaf resources by id: [mgr+0x8a8] (size max(0, (int32_t)[mgr+0x8a0])); null when the handle or its
    /// +0x150 is null (the ShootLeaf cast's walk)
    std::vector<const ResParamNode*> leaves;
};

struct ShootBranchTargets {
    uint8_t* params = nullptr;                  // [mgr+0xc0] (UboShootBranchParam's data)
    std::vector<BlockMember> params_members;    // [[mgr+0xb8]]
    uint8_t* lowtree = nullptr;                 // [mgr+0x628] (SsboVegeBehaviour_LowTree's data)
    std::vector<BlockMember> lowtree_members;   // [[mgr+0x620]]
    bool lowtree_stride_col3 = false;           // [mgr+0x65b] bit 3
};

/// vegetation_shootbranch_params 0x80cabe50 (mgr, log)
void vegetation_shootbranch_params(const ShootBranchInputs& in, ShootBranchTargets& out);

}  // namespace hr::port::foliage
