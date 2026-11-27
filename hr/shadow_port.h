// The sun shadow's cascade records on the ports (hr/port/shadow): sun_shadow_cascade_ranges 0x80732f40 with its
// records' setup (cascade_record_setup: the light basis, the slice body, the LiSPSM fit, the cull planes), then
// sun_shadow_record_refit f_807318b0 per cascade, as sun_shadow_view_update 0x80731040 calls them (0x80731464,
// 0x807314c8..0x807314fc). The inputs are the view update's state at the ranges' call (engine block 0x20600 | view,
// model_mirror.c mirror_shadow_ranges): F's fields, the fit state F+0x152c, the splits and margins, the records.
// sun_shadow_view_update itself is not ported (its fit state, its splits from the config, and f_83566020 between the
// ranges and the refits): ShadowPort::f_83566020_calls counts the calls the view update would make there.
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
};

/// Runs the focus smoothing and the split update (their blocks when given, else the ranges' inputs as handed over), then
/// the ranges, the setups and the refits; false (why set): a block too short or a count past the blocks' caps
bool shadow_port_run(const std::vector<uint8_t>& block, const std::vector<uint8_t>* split,
                     const std::vector<uint8_t>* focus_block, ShadowPort& out, std::string& why);

}  // namespace hr
