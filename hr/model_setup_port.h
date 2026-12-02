// The model setup ports (hr/port/model) run per live unit on the bfres file and the handed-over setup inputs
// (SceneInputs::model_setup_inputs, engine block 0x21f00); the engine's own values the renderer reads (Instance::
// path_flags, unit_2fc, instanced_items, cascade_*) are their check values.
//
// Step 1: model_instance_setup's occluder fragment (instance_setup_occluder_flags 0x80514dbc..0x80514f70): the items'
// path flags 0xc1 (ItemPathFlag::kOccluderSubmeshes) and the unit's h+0x2fc bits 7 / 10.
#pragma once

#include <string>
#include <vector>

#include "renderer.h"
#include "scene_inputs.h"

namespace hr {

/// The item bits (SI+0x54) these steps own
constexpr uint32_t kSetupItemBits = 0xc1 | 0x2 | 0x200;

/// The ports' outputs for one unit
struct ModelSetupResult {
    uint32_t instance = ~0u;
    std::vector<uint32_t> path_flags;   // (by shape index: SI+0x54 as the ports wrote it, the bits they own)
    uint16_t unit_2fc = 0;              // (h[unit+0x2fc], the bits the ports own)
};

/// Runs the ported setup steps on every unit of `in` with an hr instance, checks them against the instances'
/// handed-over values through hr::port_check (one summary line, and the first differing units' lines) and returns
/// the results. why: units left out and why (counted)
std::vector<ModelSetupResult> model_setup_port_run(const std::vector<SceneInputs::ModelSetupInputs>& in,
                                                   const std::vector<Instance>& instances, long long present, std::string& why);

}  // namespace hr
