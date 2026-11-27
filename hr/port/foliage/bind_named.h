// UNVERIFIED cull_ubo_bind_named 0x80583170 (0x80583170..0x80583c40), cull_header_bind_named 0x805848d0
// (0x805848d0..0x80585a60) and cull_list_bind_named 0x80585c40 (0x80585c40..0x80586fd0): the binds part; the
// location-by-name part is a hook
//
// cull_ubo_bind_named(cmd holder, program, name, hint, ubo, 0): the location word is the program's cached word
// [[prog+0x50] + 16 * (hint < [prog+0x48] ? hint : 0)] (sbfiz: the index sign-extended); when it is 0xffffffff
// (the word re-joined from its bytes) the location comes from f_80655ea0({-1, name}, prog) (the program's reflection
// by name) and ubo_object_bind_uniform 0x8029f590(ubo, cmd holder, &location, 0) binds; else the function's inline
// copy of the same bind (address = [ubo+0x80] + (u32)([ubo+0x48] * ([ubo+0x4a] >> 4)) * aligned size, umull /
// umaddl; size [ubo+0x40]; the stages by the word's mode byte as render/ubo_object_bind.h; the fast path writing the
// bind command words when the command memory has room is the same nvnCommandBufferBindUniformBuffer call).
// Both bind paths are render::ubo_object_bind_member(ubo, job, location, 0) (I: ubo_object_bind_uniform and the inline
// copies have ubo_object_bind's structure; the address' unsigned vs signed index only differs past 2^31).
//
// cull_header_bind_named(cmd holder, program, name, block) and cull_list_bind_named(cmd holder, program, name, list):
// the location from the program's per-stage resource tables by name (inline: strcmp, a '[' array suffix retried
// without it, the stage mask [prog+0x168] against the table at 0x83f47500), then the same bind of the block (header)
// or of the list's current ring block ([list+0x20] + 0x90 * ([list+0x10] < [list+0x18] ? [list+0x10] : 0)).
// U: whether the inline lookups search the same tables as f_80655ea0 (uniform blocks) or the storage-block tables;
// the hook takes the caller's kind. The program lock (+0x10 / +0x14 spin and f_80654d70) is not reproduced.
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
