// UNVERIFIED cull_ubo_bind_named 0x80583170, cull_header_bind_named 0x805848d0, cull_list_bind_named 0x80585c40.
// Structure and the I / U items: bind_named.h.
#include "port/foliage/bind_named.h"

#include "port/render/ubo_object_bind.h"

namespace hr::port::foliage {

void cull_ubo_bind_named(const render::JobHolder& job, const NamedBindProgram& prog, const char* name, uint32_t hint,
                         const render::UniformObject& ubo, NamedBindHooks& h) {
    const uint32_t n = (uint32_t)prog.cached_words.size();
    const uint32_t at = (hint < n) ? hint : 0;                        // cmp w3, w8; csel lo (0x805831b8)
    uint32_t word = n ? prog.cached_words[at] : 0xffffffffu;
    if (word == 0xffffffffu) word = h.location_by_name(prog, name, NamedBindKind::kUbo);   // 0x8058334c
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
