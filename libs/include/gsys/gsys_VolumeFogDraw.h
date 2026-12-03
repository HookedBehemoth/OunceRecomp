#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

struct VolumeFogDrawInput {
    RenderPipeline* pPipeline = nullptr;
    RmViewRecord* pView = nullptr;
    const void* pPart = nullptr;   // a texture sampler
};

/// The frame's volumes of the fog, from its areas and lights (volume_fog_chain_record)
void DrawVolumeFogVolumes(EnvVolumeFog& fog, agl::DrawHolder& holder, const VolumeFogDrawInput& input);

}  // namespace gsys
