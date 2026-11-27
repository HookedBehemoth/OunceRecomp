// Verified against vegetation_tex_param_block_pack 0x80cb3c40..0x80cb4288, vegetation_tex_record_pack
// 0x80cae3f0 (871 instructions, whole) and f_80caf250 (vegetation_flower_param_pack) 0x80caf250..0x80cb0220 by line on 2026-11-27:
// 0 deviations fixed
//
// Translation unit (I): the vegetation manager's block packers (next to vegetation_shoot_param_pack 0x80cb14e0, the
// caller of the block pack, which also uses the record pack for the 0x4000 block mgr+0x250).
//
// vegetation_tex_param_block_pack(mgr, log): fills the block mgr+0x4f8 (data [mgr+0x510], members [[mgr+0x508]]):
//   member 0: 0x40 entries of 0x50 bytes, entry k from the texture-set list [mgr+0xbd8] (count [mgr+0xbd0]): {n = min(
//     element count, 4), the element texture ids (bytes), the weights (bytes, or -1), the weight scale, n colours
//     (a * rgb, 0)}; a missing entry is {1, 0, 0xff, -, (1, 1, 1, 0)};
//   member 1: [mgr+0x7f8] records (at most 0x80) of 0x80 bytes from vegetation_tex_record_pack(mgr+0x7e0, k);
//   then ubo_object_flush(mgr+0x4f8, 0) (a hook).
// Both copy into the member's offset plus k * size (memcpy; no element stride).
//
// Game state: the texture-set resources (each handle's +0x150 resource, its elements through the parent segments,
// each element's name, weight and colour through their parameter getters), the texture id lookup f_80cb21f0 (mgr+
// 0x7e0, name), the record resources' parameter arrays (f_80caf190 / f_80caf1f0 and their element getters). These
// are inputs or hooks below. The handles' reference counts (ldadd / cas on +0x164, the release queue push at 1) and
// the "not found" log (log & 1, f_80cb1480 / f_8071b8f0) are not reproduced.
// U: a missing entry leaves +0xc and colours 1..3 as the previous entry's (the stack buffer sp+0x28 is reused; before
// the first entry: uninitialised). The port carries them from `entry_carry`.
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

#include "port/foliage/task_block_fill.h"

namespace hr::port::foliage {

/// One element of a texture set (the resource's elements in index order: the parent segments' first)
struct TexSetElement {
    int32_t texture_id = 0;          // f_80cb21f0(handle, mgr+0x7e0, [f_80cb42f0(element)]): [result] or 0 when null
    float weight = 0;                // [f_80cb4290(element)]
    float color[4] = {};             // f_80cb3be0(element): r, g, b, a
};

/// One entry of the list [mgr+0xbd8]
struct TexSetEntry {
    bool present = false;            // the handle is set and its +0x150 resource is set
    std::vector<TexSetElement> elements;   // f_80021a20(resource) elements
};

/// A Res* parameter node after the cast: the walk's input. `bytes` is the node's object from +0 (own bytes and fields);
/// `parent` is the cast result of the node's live parent link (+0x10 set, link +0x18 non-null with +0xc equal to the
/// node's +0x20, object non-null, cast vfunc 0 with the type static), or null when the walk stops there.
struct ResParamNode {
    std::vector<uint8_t> bytes;
    const ResParamNode* parent = nullptr;
    /// Pointer fields read by the packers (field offset, the node it points to)
    std::vector<std::pair<uint32_t, const ResParamNode*>> pointers;
};

/// The parameter walk of the packers: the first node from `n` up whose own byte has bit 0 set, or the last node
/// reached (no live parent / a null cast)
const ResParamNode& res_param_owner(const ResParamNode& n, uint32_t own_byte);
uint32_t res_param_u32(const ResParamNode& n, uint32_t own_byte, uint32_t field);
uint8_t res_param_u8(const ResParamNode& n, uint32_t own_byte, uint32_t field);
float res_param_f32(const ResParamNode& n, uint32_t own_byte, uint32_t field);
/// The pointer field `field` of the owner (null when the input does not list it)
const ResParamNode* res_param_ptr(const ResParamNode& n, uint32_t own_byte, uint32_t field);

/// The texture-set record source (vegetation_tex_record_pack's table entry; table+0x20 handles, +0x18 count)
struct TexRecordSource {
    bool present = false;            // the entry (index < [table+0x18] ? index : 0) is set and its +0x150 is set
    uint32_t head[3] = {};           // f_80cae390(handle): 8 bytes + a word -> +0x00 / +0x08
    /// The two parameter arrays of the +0x150 resource (f_80caf190: points 0..3, f_80caf1f0: points 0..2), each
    /// point read by the array's element getter (point k = k < count ? element k : element 0, through the chained
    /// segments): the point's +0 (float) and +4 (word)
    float a_x[4] = {};
    uint32_t a_y[4] = {};
    float b_x[3] = {};
    uint32_t b_y[3] = {};
};

/// vegetation_tex_record_pack 0x80cae3f0 (table, out, index): the 0x80-byte record
void vegetation_tex_record_pack(const TexRecordSource& src, uint8_t out[0x80]);

struct TexBlockInputs {
    std::vector<TexSetEntry> entries;          // [mgr+0xbd8], count [mgr+0xbd0]
    std::vector<TexRecordSource> records;      // vegetation_tex_record_pack's sources by index 0..[mgr+0x7f8]-1
    uint32_t record_count = 0;                 // [mgr+0x7f8]
    uint32_t entry_carry[0x10] = {};           // U: the stack words sp+0x34..+0x77 before the first entry
};

/// vegetation_tex_param_block_pack 0x80cb3c40 (mgr, log): writes `data` (the block's current copy) at the members'
/// offsets
void vegetation_tex_param_block_pack(const TexBlockInputs& in, const std::vector<BlockMember>& members,
                                     uint8_t* data);

/// One entry of f_80caf250's list ([mgr+0x908], count [mgr+0x900])
struct FlowerEntry {
    bool present = false;            // the handle is set and its +0x150 resource is set
    uint32_t texture_id = 0;         // f_80cb21f0(handle, mgr+0x720, [f_80cb2060(handle)]): [result], or 0 when null
    const ResParamNode* res = nullptr;   // the +0x150 resource (the parameter walk's start)
};

struct FlowerBlockInputs {
    uint32_t count = 0;                       // [mgr+0x8e8]: entries packed (at most 0x80)
    std::vector<FlowerEntry> entries;         // [mgr+0x908] (size max(0, (int32_t)[mgr+0x900]): ldrsw, b.ge)
    std::vector<TexRecordSource> records;     // the table mgr+0x720: [mgr+0x740] (size [mgr+0x738])
};

/// f_80caf250 (mgr, log) 0x80caf250..0x80cb0220: the flower block mgr+0x2d8 (data [mgr+0x2f0], members [[mgr+0x2e8]]):
/// member 0: 0x40-byte entries k < count (k <= 0x7f), written only for present entries (+0x1c is never written):
///   +0 id, +4 / +8 / +0xc / +0x10 / +0x14 the words +0x44 / +0x40 / +0x50 / +0x4c / +0x48 (own bytes +0x57 / +0x58 /
///   +0x56 / +0x59 / +0x5a), +0x18 the byte +0x54 (own +0x5b), +0x20..+0x3c the id's record (records[id < size ? id :
///   0], which must be set: the engine reads its +0x150 unchecked) curve a points 0..3 as (x * 2 - 1, y);
/// member 1: the records [mgr+0x738] (at most 0x80) through vegetation_tex_record_pack(mgr+0x720, k), 0x80 each;
/// then ubo_object_flush(mgr+0x2d8, 0) (not reproduced). Hand-ledger and log as in the block pack.
void vegetation_flower_param_pack(const FlowerBlockInputs& in, const std::vector<BlockMember>& members, uint8_t* data);

/// The record loop shared by the three packers: n = `count` records (at most 0x80) at `offset` + k * 0x80
void tex_record_loop(const std::vector<TexRecordSource>& records, uint32_t count, uint32_t offset, uint8_t* data);

}  // namespace hr::port::foliage
