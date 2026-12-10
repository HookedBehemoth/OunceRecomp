#pragma once
// The scene's update before its pictures (scene_resolution_update): libs' (gsys::UpdateScene), with the scene kept for the host,
// whose frame rate and render scale read the 3D's scale from it (games/oot/patches/frame_rate.c, hos_res_module)

#include "engine/engine_Boundary.h"

namespace gsys {
struct RmScene;
}  // namespace gsys

namespace hrhost {

/// scene_resolution_update(scene, paused)
GUEST_REPLACE(scene_resolution_update) void UpdateScene(gsys::RmScene& scene, bool isPaused);

}  // namespace hrhost
