// W3's captured inputs (GuestTag::kOcclusion, games/oot/patches/model_mirror.c struct occlusion_rec): pass_occlusion_depth
// 0x802ad740's DepthBufferEx fields and blocks and the query set f_80684b20 draws (libs agl::DepthBufferEx, agl::OcclusionQuerySet).
// The layouts here equal model_mirror.c's (static_assert'ed sizes).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hr {

struct GuestObjects;

/// A uniform / storage object as captured: its 0x90 bytes, its vtable's +0x28 / +0x50 (guest addresses), its current copy's
/// size taken
struct OcclusionRecUobj {
    uint8_t bytes[0x90];
    uint64_t align_fn, bind_fn;
    uint32_t copy_bytes, pad;
};
struct OcclusionRecQuery {
    uint64_t test, program, draw, report;
    uint16_t c, mask;
    uint8_t f, kind, pad[2];
    uint32_t marks;
};
struct OcclusionRecHead {
    uint64_t dbx;
    uint8_t head[0x18];
    uint32_t grid_x, grid_y;
    int32_t viewport_mode;
    uint32_t have_queries;
    OcclusionRecUobj view, work, slot;
    uint32_t q_flags, q_count, q_views;
    float point_size;
    uint8_t q_view, q_colour, pad[2];
    uint32_t pad2;
    OcclusionRecUobj objects, view_block;
};
static_assert(sizeof(OcclusionRecUobj) == 0xa8 && sizeof(OcclusionRecQuery) == 0x30 && sizeof(OcclusionRecHead) == 0x390);

struct OcclusionInputs {
    bool valid = false;
    OcclusionRecHead head{};
    std::vector<OcclusionRecQuery> queries;
    std::vector<uint8_t> view, work, slot, objects, view_block;   // (the current copies' bytes)
};

/// The frame's last occlusion record; false and why when none or short
bool parse_occlusion(const GuestObjects* go, OcclusionInputs& out, std::string& why);

}  // namespace hr
