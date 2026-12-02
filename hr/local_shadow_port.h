// N11, the local shadows' lists (the pass lists of the lights and the casters' list) computed by hr: libs
// gsys::SubmitModelShadowLists (cull_cpu_shapes' region F / model_mgr_shadow_lists_submit) run per model on hr-side
// objects rebuilt from the hand-over EB_LOCAL_SHADOW_LISTS_IN (hrhost/engine_blocks.h struct lsl_header: the lists
// before the present's first region F, each model at its region F, the occluder's answers), checked with
// hr::port_check against the pass's inputs 0x21700 of the same present (SceneInputs::LocalShadowInputs).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "scene_inputs.h"

namespace hr {

struct LocalShadowListsRun {
    bool ran = false;
    std::string why;     // (not ran: why)
    std::string log;     // what ran, what was left out, the checks' summary
    SceneInputs::LocalShadowLists lists;
};

/// Rebuilds the local shadows from the hand-over (data, size) of `present` and runs every model's lists on them; with
/// `check` (0x21700 of the same present) checks the pass list's record counts, the casters' models and the lights'
/// kDrawDepth / sign bits of the shadow the pass drew
LocalShadowListsRun local_shadow_lists_run(const uint8_t* data, size_t size, long long present,
                                           const SceneInputs::LocalShadowInputs* check);

}  // namespace hr
