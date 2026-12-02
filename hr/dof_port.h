// The depth of field's numbers: libs' gsys::DofSettings::UpdateView (the game's 0x8034c1b0) on the settings the game held
// when it called it (EB_DOF_IN), then the final draw's uniform (gsys::DofFinalUniform).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hr {

struct DofRun {
    bool ran = false;
    std::string why;          // (not ran: why)
    bool draws = false;       // the stage is on and blurs something
    bool near_blur = false;   // the near field is blurred too (hr's program only blurs the far field)
    float level[4] = {}, range[4] = {}, scale[4] = {}, offset[4] = {}, depth_mode[4] = {};
};

DofRun dof_run(const std::vector<uint8_t>& block, float near_z, float far_z);

}  // namespace hr
