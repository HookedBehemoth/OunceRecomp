#pragma once

// The game's own NVN procs: the slots its code calls NVN through, filled at boot

namespace nn::gfx {

/// The game's NVN proc slots filled, each with what engine::GetNvnProc has for its name: 735 names in the game's order, not
/// the slots' (nvn_procs_load, which only agl::DisplayFrame::InitializeGraphicsSystem calls: with the driver's getter,
/// before the device is made and after)
void LoadGameProcs();

}  // namespace nn::gfx
