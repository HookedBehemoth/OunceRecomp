// The local shadows' drawing with NVN

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_LocalShadow.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

/// What the visibility program reads
struct VisibilityValues {
    nn::util::Float3 center = {};
    f32 unk0c = 0.0f;         // the light's unk7f4
    f32 unk10 = 0.3f;
    u32 cells = 0;
    f32 unk18 = 0.5235988f;   // 30 degrees
    u32 samplesOfCell = 0;
};
static_assert(sizeof(VisibilityValues) == 0x20);

void BindUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, agl::TextureSamplerData& sampler) {
    agl::record::BindTexture(holder, program, slot, reinterpret_cast<agl::TextureSampler&>(sampler));
}

void CountVisibility(LocalShadowLight& light, agl::DrawHolder& holder, const agl::ShaderProgram& program,
                     const LocalShadowVisibilityInput& input) {
    constexpr u32 kSamplesOfCell = 12;
    constexpr u32 kSamplesOfGroup = 128;
    const u32 sampleCount = light.visibilityCells * kSamplesOfCell;
    if (sampleCount >= kSamplesOfGroup) return;
    VisibilityValues values;
    values.center = {(light.box.max.x + light.box.min.x) * 0.5f, (light.box.max.y + light.box.min.y) * 0.5f,
                     (light.box.max.z + light.box.min.z) * 0.5f};
    values.unk0c = light.unk7f4;
    values.cells = light.visibilityCells;
    values.samplesOfCell = kSamplesOfCell;
    BindUniform(holder, program, 2, agl::GetUniformRing().Allocate(&values, sizeof(values)));
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindUniform(holder, program, 1, *input.pEnvBlock);
    agl::record::ResolveProgram(program.state.lock, program);
    engine::GetCalls().gpu_sum_reset(&light.GetVisibilityBlock(), &holder, sizeof(f32));   // (the dispatch adds to it)
    agl::record::BindBlock(holder, light.GetVisibilityBlock(), program.GetStorageBlockLocation(0), 0);
    BindTexture(holder, program, 0, *input.pShadow);
    BindTexture(holder, program, 1, *input.pLight);
    if (input.pProjection != nullptr) BindTexture(holder, program, 2, *input.pProjection);
    const u32 groupCount = (sampleCount + kSamplesOfGroup - 1) / kSamplesOfGroup;
    nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, groupCount, 1, 1);
}

}  // namespace

void LocalShadowManager::CountLightVisibility(agl::DrawHolder& holder, const LocalShadowVisibilityInput& input) {
    constexpr u32 kSeen = LocalLightFlag::kDrawDepth | LocalLightFlag::kBox15;
    if ((flags & LocalManagerFlag::kNoVisibility) != 0) return;
    const agl::ShaderProgramVariations& variations = *pVisibilityProgram->pVariations;
    const u32 variation = input.pProjection != nullptr ? variations.pOptions[0].stride : 0u;
    const agl::ShaderProgram& program = *variations.GetVariation(variation);
    agl::record::BindProgram(holder, program);
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&mutex);
    for (s32 i = 0; i < activeLightCount; i++) {
        LocalShadowLight& light = *ppActiveLights[i]->pLight;
        if ((light.flags & kSeen) == kSeen) CountVisibility(light, holder, program, input);
    }
    calls.unlock_mutex(&mutex);
}

}  // namespace gsys
