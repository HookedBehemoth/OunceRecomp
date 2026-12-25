#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_BakeStream.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_UniformRing.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

struct Values {
    f32 first[2] = {};
    f32 second[2] = {};
    f32 last = 0.0f;
    f32 value = 0.0f;
    u32 unk18[2] = {};
};
static_assert(sizeof(Values) == 0x20);

void BindUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(slot), 0);
}

void BindStorage(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetStorageBlockLocation(slot), 0);
}

void BindSum(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::ShaderStorageBlock& sum) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(sum, holder, program.GetStorageBlockLocation(slot), 0);
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, agl::TextureSamplerData& sampler) {
    agl::record::BindTexture(program, holder, slot, sampler);
}

void BindValues(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const void* pValues, u64 size) {
    BindUniform(holder, program, slot, agl::GetUniformRing().Allocate(pValues, size));
}

void DispatchOnce(agl::DrawHolder& holder) { nn::gfx::CommandBuffer(holder.pCommands).Dispatch(1, 1, 1); }

}  // namespace

void SceneShadingAnalyzer::SumA(agl::DrawHolder& holder, const InputA& input) {
    if (mode == Mode::One) return;
    const agl::ShaderProgramVariations& variations = *pProgramA->pVariations;
    const agl::ShaderProgram& program = input.pProjection != nullptr ? *variations.pPrograms : *variations.pDefault;
    agl::record::BindProgram(program, holder);
    const SceneShadingAnalyzerParam& param = *pParamResource->pParam;
    Values values;
    const f32 (&first)[2] = param.Inherited<&SceneShadingAnalyzerParam::shadowSamplingRangeScale>();
    const f32 (&second)[2] = param.Inherited<&SceneShadingAnalyzerParam::shadowSamplingRangeOffset>();
    for (s32 i = 0; i < 2; ++i) values.first[i] = first[i], values.second[i] = second[i];
    values.last = param.Inherited<&SceneShadingAnalyzerParam::shadowDepthLimit>();
    values.value = param.Inherited<&SceneShadingAnalyzerParam::shadowSamplingViewDepthOffset>();
    BindValues(holder, program, 2, &values, sizeof(values));
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindUniform(holder, program, 1, *input.pEnvBlock);
    BindSum(holder, program, 0, sumsA);
    BindTexture(holder, program, 0, *input.pDepth);
    BindTexture(holder, program, 1, *input.pShadow);
    BindTexture(holder, program, 2, *input.pLight);
    if (input.pProjection != nullptr) BindTexture(holder, program, 3, *input.pProjection);
    DispatchOnce(holder);
}

void SceneShadingAnalyzer::SumB(agl::DrawHolder& holder, const InputB& input) {
    const agl::ShaderProgram& program = *pProgramB->pVariations->GetVariation(static_cast<u32>(nn::util::Max(variationB, 0)));
    agl::record::BindProgram(program, holder);
    const SceneShadingAnalyzerParam& param = *pParamResource->pParam;
    Values values;
    const f32 (&first)[2] = param.Inherited<&SceneShadingAnalyzerParam::probeSamplingRangeScale>();
    const f32 (&second)[2] = param.Inherited<&SceneShadingAnalyzerParam::probeSamplingRangeOffset>();
    for (s32 i = 0; i < 2; ++i) values.first[i] = first[i], values.second[i] = second[i];
    values.last = param.Inherited<&SceneShadingAnalyzerParam::probeDepthLimit>();
    values.value = param.Inherited<&SceneShadingAnalyzerParam::probeSamplingViewDepthOffset>();
    BindValues(holder, program, 2, &values, sizeof(values));
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindUniform(holder, program, 1, *input.pEnvBlock);
    BindStorage(holder, program, 0, s_pProbeManager->block);
    BindStorage(holder, program, 1, tint);
    BindSum(holder, program, 2, sumsB);
    BindTexture(holder, program, 0, *input.pDepth);
    DispatchOnce(holder);
}

void SceneShadingAnalyzer::SumC(agl::DrawHolder& holder, const InputC& input) {
    const agl::ShaderProgram& program = *pProgramC->pVariations->pDefault;
    agl::record::BindProgram(program, holder);
    const SceneShadingAnalyzerParam& param = *pParamResource->pParam;
    Values values;
    const f32 (&first)[2] = param.Inherited<&SceneShadingAnalyzerParam::innerMaskSamplingRangeScale>();
    const f32 (&second)[2] = param.Inherited<&SceneShadingAnalyzerParam::innerMaskSamplingRangeOffset>();
    for (s32 i = 0; i < 2; ++i) values.first[i] = first[i], values.second[i] = second[i];
    values.last = param.Inherited<&SceneShadingAnalyzerParam::innerMaskDepthLimit>();
    values.value = param.Inherited<&SceneShadingAnalyzerParam::innerMaskSamplingViewDepthOffset>();
    BindValues(holder, program, 1, &values, sizeof(values));
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindSum(holder, program, 0, sumsC);
    agl::record::Sampler samplers[3] = {agl::record::Sampler(true), agl::record::Sampler(true), agl::record::Sampler(true)};
    constexpr u8 kNearest = 0;
    constexpr u8 kNearestMip = 1;
    for (agl::record::Sampler& sampler : samplers) sampler.Get().SetFilter(kNearest, kNearest, kNearestMip);
    for (u32 i = 0; i < 3; ++i) samplers[i].Get().Show(*input.pTextures[i]);
    for (u32 i = 0; i < 3; ++i) samplers[i].Bind(holder, program, i);
    DispatchOnce(holder);
}

void SceneShadingAnalyzer::MakeRecord(agl::DrawHolder& holder, agl::TextureSamplerData& texture) {
    const agl::ShaderProgram& program = *pRecordProgram;
    agl::record::BindProgram(program, holder);
    BindTexture(holder, program, 0, texture);
    BindUniform(holder, program, 0, light);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(tint, holder, program.GetStorageBlockLocation(0), 0);
    DispatchOnce(holder);
}

void SceneShadingAnalyzer::AddCube(agl::DrawHolder& holder, const InputB& input) {
    constexpr u16 k2dArray = 3;
    constexpr u32 kGroupShift = 4;
    constexpr u32 kFaceCount = 6;
    const agl::DynamicTextureShape& shape = input.pDepth->shape;
    const s32 lastLevel = static_cast<s32>(shape.levels) - 1;
    const u32 level = static_cast<u32>(cubeLevel < 0 ? 0 : nn::util::Min(cubeLevel, lastLevel));
    const u32 width = nn::util::Max<u32>(shape.width >> (level & 31u), 1);
    const u32 height = nn::util::Max<u32>(shape.height >> (level & 31u), shape.type == k2dArray ? shape.height : 1u);
    const agl::ShaderProgram& program = *pCubeProgram->pVariations->pDefault;
    agl::record::BindProgram(program, holder);
    BindTexture(holder, program, 0, *input.pDepth);
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindUniform(holder, program, 1, *input.pEnvBlock);
    const f32 values[3] = {static_cast<f32>(width), static_cast<f32>(height), static_cast<f32>(level)};
    BindValues(holder, program, 2, values, sizeof(values));
    BindStorage(holder, program, 0, tint);
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch(width >> kGroupShift, height >> kGroupShift, kFaceCount);
}

}  // namespace gsys
