// Verified against vegetation_shoot_param_register 0x80cb5d30 (4368 instructions, whole) and
// vegetation_undergrowth_leaf_params 0x80cb56e0..0x80cb5d24 by line on 2026-11-27: 0 deviations fixed
//
// vegetation_undergrowth_leaf_params(mgr, log) (from vegetation_shoot_param_pack 0x80cb14e0): sets [mgr+0x240] = 0,
// [mgr+0x244] = [mgr+0x888]; for each ShootLeaf parameter id i < [mgr+0x888] with slot s = [mgr+0x240] + i <= 0x11f:
// when the handle [mgr+0x8a8][i] (i < [mgr+0x8a0]) and its +0x150 resource are set:
//   - the ShapeParamExtra handle: key [mgr+0x898][i < [mgr+0x890] ? i : 0], found in the map [mgr+0xa00] (cap
//     [mgr+0xa0c]) to an index j < [mgr+0xa20], handle [mgr+0xa28][j] (an input: `extra`);
//   - clears the stack buffers' bytes (param +2..+0xa, +0xc..+0x1f; record +0, +6..+7), runs the register into the
//     0x40-byte param and the 0x90-byte record, copies them to UboShootLeafParam (mgr+0x130, member 1, s * 0x40) and
//     the 0xa280 block (mgr+0x1b8, member 1, s * 0x90);
//   - writes the Ornament SsboVegeBehaviour word (mgr+0x580, member 0, at i * stride * 4): byte +0x10c (own +0x126) |
//     byte +0x10a (own +0x132) << 1.
// Then the records [mgr+0x6b8] through vegetation_tex_record_pack(mgr+0x6a0) into mgr+0x250 member 0, and
// ubo_object_flush(mgr+0x580, 0) (not reproduced).
//
// vegetation_shoot_param_register(mgr, log, param, record, &handle, &extra): see ShootLeafSource for the inputs; the
// fields by offset are in the .cpp. The Res fields are read through the parameter walk (tex_params.h ResParamNode).
// The ShapeParamExtra slots: when the condition byte is 1, the slot's node is [owner(own) + ptr] (the walk to the
// owner uses f_82c185a0 for the parent, I: the same walk), else only the slot's word is written (0).
//
// Game state as inputs: the name lookups (f_80cada90 / f_80cb2000 / f_80cada30 names, normalised by f_80cb2320 and
// hashed with murmur3_32, in the maps mgr+0x9a0 / mgr+0x8e0, or f_80cb21f0 in mgr+0x6a0), f_80cad9d0, f_80cadbb0,
// f_82c106f0, f_82c10750. Not reproduced: the handles' reference counts, the release queue, the logs (log & 1).
// U: the stack bytes neither cleared nor written (record +1..+3, +8..+0xf, and a slot's fields when its condition
// is not 1) keep the previous entry's values; before the first entry: uninitialised (`carry_param` / `carry_record`).
#pragma once

#include <cstdint>
#include <vector>

#include "port/foliage/task_block_fill.h"
#include "port/foliage/tex_params.h"

namespace hr::port::foliage {

/// The packers' 0..1 -> byte (min(v, 1), 0 when v < 0, * 255, floored, clamped to 0..0xff; NaN gives 0), e.g.
/// 0x80cb6588..0x80cb65d0 (shoot_params.cpp's unit_byte)
uint8_t param_unit_byte(float v);

/// The ShapeParamExtra handle's data (lStack_78 / a5)
struct ShapeExtraSource {
    bool present = false;            // the handle and its +0x150 are set
    uint32_t w30 = 0;                // [f_82c106f0(...)]
    uint32_t w34 = 0, w38 = 0, w3c = 0;   // f_82c10750(res): +0, +4, +8
};

struct ShootLeafSource {
    bool present = false;            // the handle (a4) and its +0x150 resource are set
    const ResParamNode* res = nullptr;   // the +0x150 resource
    /// The node tree id: the name f_80cada90(res) looked up in mgr+0x9a0: found -> the value, else (or an empty name) 0
    int32_t node_tree_value = 0;
    /// [owner(+0x14c) + 0x50] non-empty: its lookup in mgr+0x8e0 (found -> the value, else 0xffffffff)
    bool lod_name_set = false;
    uint32_t lod_value = 0xffffffffu;
    uint32_t tex_id_a = 0;           // f_80cb21f0(mgr+0x6a0, f_80cb2000(res)): [result] or 0 when null -> record +5
    uint32_t tex_id_b = 0;           // f_80cb21f0(mgr+0x6a0, f_80cada30(res)): [result] or 0 -> record +4
    float f_80cad9d0 = 0;            // [f_80cad9d0(res)]
    float f_80cadbb0 = 0;            // [f_80cadbb0(res)]
    ShapeExtraSource extra;
};

/// vegetation_shoot_param_register 0x80cb5d30: fills `param` (0x40) and `record` (0x90) in place (the bytes it does
/// not write keep their contents)
void vegetation_shoot_param_register(const ShootLeafSource& s, uint8_t param[0x40], uint8_t record[0x90]);

struct UndergrowthInputs {
    uint32_t count = 0;                        // [mgr+0x888]
    std::vector<ShootLeafSource> leaves;       // by parameter id: [mgr+0x8a8] (size [mgr+0x8a0]); `present` as above
    std::vector<TexRecordSource> records;      // the table mgr+0x6a0 (size [mgr+0x6b8])
    uint8_t carry_param[0x40] = {};            // U: the stack buffers before the first entry
    uint8_t carry_record[0x90] = {};
};

struct UndergrowthTargets {
    uint8_t* leaf_param = nullptr;   // mgr+0x130's current copy
    std::vector<BlockMember> leaf_param_members;
    uint8_t* leaf_record = nullptr;  // mgr+0x1b8's
    std::vector<BlockMember> leaf_record_members;
    uint8_t* ornament = nullptr;     // mgr+0x580's
    std::vector<BlockMember> ornament_members;
    bool ornament_stride_col3 = false;   // [mgr+0x5cb] bit 3
    uint8_t* tex_records = nullptr;  // mgr+0x250's
    std::vector<BlockMember> tex_record_members;
    uint32_t mgr_240 = 0, mgr_244 = 0;   // written: 0, count
};

void vegetation_undergrowth_leaf_params(const UndergrowthInputs& in, UndergrowthTargets& out);

}  // namespace hr::port::foliage
