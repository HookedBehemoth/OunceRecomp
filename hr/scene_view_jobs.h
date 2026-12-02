// The scene's jobs for a view, run by the engine's own handler (libs gsys::RunSceneViewJob, the game's 0x80ad5850) on a
// scene, a pipeline and a view of hr's. A port puts its objects into the scene, the camera and the target, then runs the
// job that uses them.
#pragma once

#include <cstdint>
#include <memory>

#include "gsys/gsys_SceneJobs.h"

namespace hr {

class SceneViewJobs {
public:
    SceneViewJobs();
    ~SceneViewJobs();
    SceneViewJobs(const SceneViewJobs&) = delete;
    SceneViewJobs& operator=(const SceneViewJobs&) = delete;

    gsys::RmScene& scene();
    /// The view's first camera's frustum
    sead::Frustum& frustum();
    /// The view's slot: 0 the main view
    void set_view(uint32_t index);
    void run(gsys::ViewJob job);

private:
    struct Objects;
    std::unique_ptr<Objects> objects_;
};

}  // namespace hr
