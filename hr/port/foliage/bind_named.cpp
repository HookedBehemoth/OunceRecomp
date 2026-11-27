// Verified against cull_ubo_bind_named 0x80583170..0x80583d80, cull_header_bind_named 0x805848d0..0x80585a60,
// cull_list_bind_named 0x80585c40..0x80586fd0 and ubo_object_bind_uniform 0x8029f590 by line on 2026-11-27:
// 1 deviation fixed (cull_ubo_bind_named's fallback path: the function's own alignment calls before the lookup).
// Structure: bind_named.h.
#include "port/foliage/bind_named.h"

#include "port/render/occlusion_gated_draw.h"
#include "port/render/ubo_object_bind.h"

namespace hr::port::foliage {

void cull_ubo_bind_named(const render::JobHolder& job, const NamedBindProgram& prog, const char* name, uint32_t hint,
                         const render::UniformObject& ubo, NamedBindHooks& h) {
    const uint32_t n = (uint32_t)prog.cached_words.size();
    const uint32_t at = (hint < n) ? hint : 0;                        // cmp w3, w8; csel lo (0x805831b8)
    uint32_t word = n ? prog.cached_words[at] : 0xffffffffu;
    if (word == 0xffffffffu) {
        // 0x805831c4..0x805831d8, 0x8058330c..0x80583340, 0x805837c8: the inline copy computes the member alignment
        // before the word test, comparing [[ubo]+0x28] with kUboAlignmentGet only (ssb_alignment_get, a pure getter,
        // is called like any other function); the cached path's binds use it, the fallback recomputes it in
        // ubo_object_bind_uniform. The hook calls for a function that is neither (twice) come first here.
        const uint64_t f = ubo.vtable->alignment;
        if (f != render::kUboAlignmentGet && f != render::kSsbAlignmentGet) {
            (void)render::uniform_object_alignment(f, &ubo);                                // blr x8 (0x80583324)
            (void)render::uniform_object_alignment(f, &ubo);                                // blr x8 (0x805837d0)
        }
        word = h.location_by_name(prog, name, NamedBindKind::kUbo);                          // 0x80583364
    }
    // the cached path's inline binds (0x805831fc..0x80583d80) and ubo_object_bind_uniform 0x8029f590 (the fallback)
    // are ubo_object_bind_member's binds, see bind_named.h
    render::ubo_object_bind_member(ubo, job, word, 0);
}

void cull_header_bind_named(const render::JobHolder& job, const NamedBindProgram& prog, const char* name,
                            const render::UniformObject& block, NamedBindHooks& h) {
    render::ubo_object_bind_member(block, job, h.location_by_name(prog, name, NamedBindKind::kHeader), 0);
}

void cull_list_bind_named(const render::JobHolder& job, const NamedBindProgram& prog, const char* name,
                          const NamedBindList& list, NamedBindHooks& h) {
    const uint32_t count = (uint32_t)list.blocks.size();
    const uint32_t at = (list.current < count) ? list.current : 0;    // 0x80585c68
    render::ubo_object_bind_member(list.blocks[at], job, h.location_by_name(prog, name, NamedBindKind::kList), 0);
}

}  // namespace hr::port::foliage
