// The sun shadow on the ports (hr/port/shadow), the main view's:
//  1. with the view update's block (EB_SHADOW_VIEW_UPDATE | 0, model_mirror.c mirror_shadow_view_update) and the
//     light's (EB_SHADOW_LIGHT | 0): sun_shadow_view_update 0x80731040 whole (the light's fit state, the splits from the
//     config, F+0x2d0 / +0x2f0, the ranges with the records' setup, the clip planes, the refits). Without it: the ranges
//     and the refits alone on the ranges' inputs (engine block 0x20600 | view, model_mirror.c mirror_shadow_ranges),
//     whose values are otherwise check values (the fit state, the splits);
//  2. with the bind's block (EB_SHADOW_BIND | 0) and the view element E's views: view_slots_shadow_bind 0x803594d0's
//     cascade part (cascade_records_fit, the cascade cameras and projections, view_camera_set on views 5..7 with
//     sead_persp_proj_inline_b's port); the cull's caster boxes R+0x358..+0x48f are the bind block's (the cull runs
//     between the view update and the bind; not ported here). Check values: the bind block's F words and records,
//     E's views 5..7 as handed over (after the bind);
//  3. with the cascade words' block (EB_SHADOW_WORDS | 0): ubo_shadow_cascade_write's cascade words (m7, m8, m9, m25).
// Not run: the target's descriptor sync and allocation (F+0x408 / +0x428 are the bind block's), the light's vfunc
// +0x88 (its directions are the light block's), the write to [A+0x228]'s records (not read by hr).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "port/cull/cascade_box.h"

namespace hr {

struct ShadowPort {
    struct State;                                        // (the port's objects: F, the fit state, the records and
    std::shared_ptr<State> state;                        // their body storage, the splits and margins)
    int32_t cascade_count = 0;                           // F+0x250 after the ranges
    uint8_t fit_type = 0;                                // the fit state's +0x70
    uint32_t depth_mode = 0;                             // [[g_84ca5858]]
    uint8_t vsm = 0;                                     // F+0x3e8 (1: sun_shadow_vsm_pass after the cascades)
    uint32_t f_83566020_calls = 0;                       // the view update's f_83566020 calls (not ported)
    // (the split update, sun_shadow_split_update 0x80492370, on its entry block 0x20700 | view, with the focus from
    // view_focus_smooth 0x8035d270 on its block 0x20800 | view: F+0x250, the margins and the records' matrix calc types
    // into the ranges' inputs, the splits when A+0x234 bit 1 is set, and the skip limits [K+0xd88 + 8k] for k < n)
    bool split_run = false, focus_run = false, splits_from_split = false;
    float focus = 0, focus_engine = 0;                   // (the port's focus; the one the env update copied, a check value)
    uint32_t split_checks = 0, split_equal = 0;          // (F+0x250, the margins, the calc types against the view update's)
    float skip_limit[16] = {};
    int32_t skip_count = 0;
    uint32_t shadow_count = 0;                           // K+0xd58
    /// The records' cull planes and F as cull_cpu_shapes reads them (port/cull/cascade_box.h)
    std::vector<port::cull::ShadowCascadePlanes> planes;
    port::cull::SunShadow cull;
    // (the view update, the bind and the words on the ports, and their check values: "equal / compared")
    bool view_update_run = false, bind_run = false, words_run = false;
    uint32_t vu_equal = 0, vu_checks = 0, rec_equal = 0, rec_checks = 0, bind_equal = 0, bind_checks = 0;
    std::string bind_left;                               // (why the bind or the words did not run)
    /// The cascades' world -> clip transforms as the bind left the views k + 5: F+0x148 (the projection) times the view
    /// (port/shadow/cascade_record_fit.h proj_times_view's form), and the projections
    float view_proj[4][16] = {}, proj[4][16] = {};
    /// ubo_shadow_cascade_write's words in m25's order (port/shadow/shadow_cascade_words.h ShadowCascadeWords: +0x00 the
    /// matrices (m7), +0x100 the texel size, +0x110 the splits (m8), +0x120 the bias (m9))
    float words[0x128 / 4] = {};
};

/// The blocks past the ranges' (null: not handed over) and the view element E's views ([E+0x18], 0x480 each, as
/// handed over at the compared present)
struct ShadowPortBlocks {
    const std::vector<uint8_t>* view_update = nullptr;   // EB_SHADOW_VIEW_UPDATE | 0
    const std::vector<uint8_t>* light = nullptr;         // EB_SHADOW_LIGHT | 0
    const std::vector<uint8_t>* bind = nullptr;          // EB_SHADOW_BIND | 0
    const std::vector<uint8_t>* words = nullptr;         // EB_SHADOW_WORDS | 0
    const uint8_t* e_views = nullptr;
    uint32_t e_view_count = 0;
};

/// Runs the focus smoothing and the split update (their blocks when given, else the ranges' inputs as handed over), then
/// the view update (or the ranges and refits alone), the bind and the cascade words as their blocks allow; false (why
/// set): a block too short, a count past the blocks' caps, or a call the blocks do not hand over
bool shadow_port_run(const std::vector<uint8_t>& block, const std::vector<uint8_t>* split,
                     const std::vector<uint8_t>* focus_block, const ShadowPortBlocks& more, ShadowPort& out,
                     std::string& why);

}  // namespace hr
