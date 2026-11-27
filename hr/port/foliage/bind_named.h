// Verified against cull_ubo_bind_named 0x80583170 (0x80583170..0x80583d80), cull_header_bind_named 0x805848d0
// (0x805848d0..0x80585a60), cull_list_bind_named 0x80585c40 (0x80585c40..0x80586fd0) and ubo_object_bind_uniform
// 0x8029f590 by line on 2026-11-27: 1 deviation fixed (the ubo fallback's alignment calls). The binds part; the
// location-by-name part is a hook
//
// cull_ubo_bind_named(cmd holder, program, name, hint, ubo, 0): the location word is the program's cached word
// [[prog+0x50] + 16 * (hint < [prog+0x48] ? hint : 0)] (sbfiz: the index sign-extended); when it is 0xffffffff
// (the word re-joined from its bytes) the location comes from f_80655ea0({-1, name}, prog) (the program's reflection
// by name) and ubo_object_bind_uniform 0x8029f590(ubo, cmd holder, &location, 0) binds; else the function's inline
// copy of the same bind (address = [ubo+0x80] + (u32)([ubo+0x48] * ([ubo+0x4a] >> 4)) * aligned size, umull /
// umaddl; size [ubo+0x40]; the stages by the word's mode byte as render/ubo_object_bind.h; the fast path writing the
// bind command words when the command memory has room is the same nvnCommandBufferBindUniformBuffer call).
// Both bind paths are render::ubo_object_bind_member(ubo, job, location, 0) (C: the same stage blocks per mode as
// ubo_object_bind; the address' umull / umaddl index vs ubo_object_bind's sxtw only differs past 2^31, and the index
// is at most 0xffff * 15). Differences that do not change the NVN calls or the hooks: cull_ubo_bind_named's inline
// copy and ubo_object_bind_uniform compare the bind slot with uniform_block_bind only, so a storage block's bind goes
// through its vfunc f_834bc160, a jump to nvnCommandBufferBindStorageBuffer with the same arguments (C); and they
// compare the alignment slot with kUboAlignmentGet only, calling ssb_alignment_get (ldr w0, [x0, #0x88]; ret). The
// inline copy computes the alignment before the word test (vfunc twice for an unknown function); on the fallback
// ubo_object_bind_uniform computes it again: the port makes the two extra hook calls before the lookup. With no
// cached words ([prog+0x48] 0) the engine still reads entry 0 (the port takes 0xffffffff).
//
// cull_header_bind_named(cmd holder, program, name, block) and cull_list_bind_named(cmd holder, program, name, list):
// the location from the program's per-stage resource tables by name (inline: strcmp, a '[' array suffix retried
// without it, the stage mask [prog+0x168] against the table at 0x83f47500), then the same bind of the block (header)
// or of the list's current ring block ([list+0x20] + 0x90 * ([list+0x10] < [list+0x18] ? [list+0x10] : 0)).
// The tables (C): the inline lookups walk the same per-stage tables as f_80655ea0 (7 stages, gated by
// g_83f47500[stage] & [prog+0x168]; the table pointer at prog+0x88 or +0x98 by stage, +0xa8 for stage 1 when
// [prog+0x21] < 2) with the per-stage byte rules for the location word of the same shape (compared for stages 1 and 3), but a different list in each table:
// f_80655ea0 (through f_80656260) searches the 16-byte entries at [t+0x18], count [t+0x14]; the header / list binds
// search those at [t+0x24], count [t+0x20] (ldr w28, [x12, #0x20] / ldur x22, [x12, #0x24] at 0x805849cc /
// 0x80584c44; 0x80585d68 / 0x80585fe0). Same entry layout (name +0, location word +8) and the same '[' retry. So
// kHeader and kList are one lookup (the table's second list: I, the storage blocks), kUbo the first (uniform blocks).
// The program lock (+0x10 / +0x14 spin and f_80654d70) is not reproduced.
#pragma once

#include <cstdint>
#include <vector>

#include "port/render/occlusion_gated_draw_types.h"
#include "port/render/job_record_types.h"

namespace hr::port::foliage {

enum class NamedBindKind : uint8_t {
    kUbo,      // cull_ubo_bind_named's fallback: f_80655ea0
    kHeader,   // cull_header_bind_named's inline lookup
    kList,     // cull_list_bind_named's inline lookup
};

/// The program's part the binds read
struct NamedBindProgram {
    std::vector<uint32_t> cached_words;   // [prog+0x50] (16-byte entries, word +0), count [prog+0x48]
};

struct NamedBindHooks {
    virtual ~NamedBindHooks() = default;
    /// The location word of the resource `name` in the program (E: the program's reflection)
    virtual uint32_t location_by_name(const NamedBindProgram& prog, const char* name, NamedBindKind kind) = 0;
};

/// The 0x28 list record (+0x10 current, +0x18 count, +0x20 the 0x90 blocks)
struct NamedBindList {
    uint32_t current = 0;
    std::vector<render::UniformObject> blocks;
};

void cull_ubo_bind_named(const render::JobHolder& job, const NamedBindProgram& prog, const char* name, uint32_t hint,
                         const render::UniformObject& ubo, NamedBindHooks& h);
void cull_header_bind_named(const render::JobHolder& job, const NamedBindProgram& prog, const char* name,
                            const render::UniformObject& block, NamedBindHooks& h);
void cull_list_bind_named(const render::JobHolder& job, const NamedBindProgram& prog, const char* name,
                          const NamedBindList& list, NamedBindHooks& h);

}  // namespace hr::port::foliage
