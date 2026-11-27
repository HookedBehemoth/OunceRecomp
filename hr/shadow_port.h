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
    uint32_t f_83566020_calls = 0;                       // the view update's f_83566020 calls (not ported)
    /// The records' cull planes and F as cull_cpu_shapes reads them (port/cull/cascade_box.h)
    std::vector<port::cull::ShadowCascadePlanes> planes;
    port::cull::SunShadow cull;
};

/// Runs the ranges, the setups and the refits on the block's inputs; false (why set): a block too short or a count
/// past the block's caps
bool shadow_port_run(const std::vector<uint8_t>& block, ShadowPort& out, std::string& why);

}  // namespace hr
