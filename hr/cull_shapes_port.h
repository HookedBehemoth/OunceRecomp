// cull_cpu_shapes (0x8009bb80) run on its port (hr/port/render/cull_cpu_shapes.h) from the handed-over guest objects
// (engine block 0x22100, hr/guest_objects.h: the objects as at the call's entry), checked with hr::port_check against
// the engine's own results.
#pragma once

#include <vector>

#include "guest_objects.h"
#include "renderer.h"
#include "scene_inputs.h"

namespace hr {

/// (b1) Region A, cull_cpu_shapes_prepare, per kCcsCall record: the model, its pass bits and material set, the first
/// view and the context built from the guest ranges; the pass bits' rebuild (ShapePassFlag::kRebuild) runs
/// model_shape_pass_bits_build's port. Check: per shape item of a unit with an hr instance, its material's view 0 entry
/// (+4 / +5 / +8) against the e+4 / e+5 / e+8 the cull read (Instance::shape_e4 / cascade_e5 / shape_e8). Units whose
/// run reaches a hook the adapter does not provide, or whose inputs were not handed over, are left out and counted by
/// reason; logs the counts
void cull_shapes_port_prepare(const GuestObjects& go, const std::vector<SceneInputs::ModelSetupInputs>* units,
                              const std::vector<Instance>& instances);

}  // namespace hr
