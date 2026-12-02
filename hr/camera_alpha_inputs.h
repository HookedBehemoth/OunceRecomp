// W4's captured inputs (GuestTag::kCameraAlpha, games/oot/patches/model_mirror.c struct camalpha_rec): f_80291fc0's (the
// camera alpha renderer's, libs gsys::CameraAlphaRenderer) object fields, view block, result block and item lists. The
// layouts here equal model_mirror.c's (static_assert'ed sizes).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "occlusion_inputs.h"

namespace hr {

struct GuestObjects;

struct CameraAlphaRecItem {
    uint32_t mode, shape;      // item+8, +0xc
    OcclusionRecUobj block;    // item+0x10
};
struct CameraAlphaRecHead {
    uint64_t x;
    uint32_t flags, views, depth_count, colour_count;   // X+0x28, +0x30, +0x58, +0x68
    uint32_t view, width, height;                      // the view index, V+0x98, V+0x9c
    int32_t viewport_mode;                             // [[g_84cb4c38]]
    uint32_t barrier_flags, pad;                       // w[[g_84ca2d60]+0x9cc]
    OcclusionRecUobj view_block, results;              // V+0x10, X+0x90
};
static_assert(sizeof(CameraAlphaRecItem) == 0xb0 && sizeof(CameraAlphaRecHead) == 0x180);

struct CameraAlphaInputs {
    bool valid = false;
    CameraAlphaRecHead head{};
    std::vector<CameraAlphaRecItem> items;              // the depth items, then the colour items
    std::vector<uint8_t> view, results;                 // the current copies' bytes
    std::vector<std::vector<uint8_t>> item_blocks;      // per item
};

/// The frame's last camera alpha record; false and why when none or short
bool parse_camera_alpha(const GuestObjects* go, CameraAlphaInputs& out, std::string& why);

}  // namespace hr
