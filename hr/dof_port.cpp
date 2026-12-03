#include "dof_port.h"
#include "engine/engine_Calls.h"
#include "stand_in.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include "../hrhost/engine_blocks.h"
#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_PostStage.h"
#include "scene_view_jobs.h"

namespace {
thread_local uint32_t t_depth_mode = 0;   // (the game's global, as the block holds it)
}

namespace agl {
u32 GetGraphicsDepthMode() {
    if (hr::t_translated_frame) return *static_cast<const u32*>(engine::GetAddresses().pGraphicsDepthMode);
    return t_depth_mode;
}
}  // namespace agl

namespace gsys {
// The game's choice of shader programs: hr draws with its own. The indirect texture's matrix: hr does not draw it
void DofContext::UpdatePrograms() { HR_STAND_IN(); }
void DofContext::UpdateIndirectMatrix() { HR_STAND_IN(); }
}  // namespace gsys

namespace hr {

DofRun dof_run(const std::vector<uint8_t>& block, float near_z, float far_z) {
    DofRun run;
    if (block.size() != sizeof(dof_in)) {
        run.why = "a block of " + std::to_string(block.size()) + " bytes";
        return run;
    }
    auto in = std::make_unique<dof_in>();
    std::memcpy(in.get(), block.data(), sizeof *in);

    t_depth_mode = in->depth_mode;

    gsys::DofSettings settings;
    gsys::DofSettings::View view;
    auto stage = std::make_unique<gsys::DofStage>();
    static_assert(sizeof settings == sizeof in->settings && sizeof view == sizeof in->view && sizeof stage->context == sizeof in->context);
    std::memcpy(static_cast<void*>(&settings), in->settings, sizeof settings);
    std::memcpy(static_cast<void*>(&view), in->view, sizeof view);
    std::memcpy(static_cast<void*>(&stage->context), in->context, sizeof stage->context);
    const gsys::DofContext* contexts[1] = {&stage->context};
    stage->contextCount = 1;
    stage->ppContexts = const_cast<gsys::DofContext* const*>(contexts);
    settings.viewCount = 1;
    settings.pViews = &view;
    settings.pStage = stage.get();

    SceneViewJobs jobs;
    jobs.scene().pDofSettings = &settings;
    jobs.frustum().fovy = in->fovy;   // (the angle the game's handler chose: the scene's own blend is off here)
    jobs.run(gsys::ViewJob_DepthOfField);

    gsys::DofDraw draw;
    draw.pContext = &stage->context;
    draw.nearZ = near_z;
    draw.farZ = far_z;
    draw.flagB = 1;   // (a perspective depth, not a linear one)
    const gsys::DofFinalUniform uniform = gsys::DofFinalUniform::Make(draw);
    std::copy(uniform.level, uniform.level + 4, run.level);
    std::copy(uniform.range, uniform.range + 4, run.range);
    std::copy(uniform.scale, uniform.scale + 4, run.scale);
    std::copy(uniform.offset, uniform.offset + 4, run.offset);
    std::copy(uniform.depthMode, uniform.depthMode + 4, run.depth_mode);
    run.draws = in->stage_on != 0 && in->stage_type == gsys::DofStage::Type_Final && gsys::DofStage::IsFinalUsed(stage->context);
    run.near_blur = stage->context.nearEnable.ref() == 1;
    run.ran = true;
    return run;
}

}  // namespace hr
