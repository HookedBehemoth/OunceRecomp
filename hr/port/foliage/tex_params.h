// UNVERIFIED vegetation_tex_param_block_pack 0x80cb3c40 (403 instructions) and vegetation_tex_record_pack 0x80cae3f0
// (871 instructions)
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

/// The texture-set record source (vegetation_tex_record_pack's table entry)
struct TexRecordSource {
    bool present = false;            // the entry (index < [table+0x18] ? index : 0) is set and its +0x150 is set
    uint32_t head[3] = {};           // f_80cae390(handle): 8 bytes + a word -> +0x00 / +0x08
    /// The two parameter arrays (f_80caf190, f_80caf1f0): element k's first component (float) and second (word)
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

}  // namespace hr::port::foliage
