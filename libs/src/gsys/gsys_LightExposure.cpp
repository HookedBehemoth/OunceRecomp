#include "gsys/gsys_LightExposure.h"

#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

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

const LightExposureParam* GetParent(const LightExposureParam& param) {
    constexpr usize kVirtual_Cast = 0;
    const agl::utl::ParameterNodeLink* pLink = param.hasParent != 0 ? param.pParentLink : nullptr;
    if (pLink == nullptr || pLink->generation != param.linkGeneration || pLink->pObject == nullptr) return nullptr;
    const engine::Addresses& addresses = engine::GetAddresses();
    // (the class's type object is made at its first use; it is only its table of virtual functions)
    *static_cast<void**>(addresses.pLightExposureType) = static_cast<u8*>(addresses.pSettingsTypeVtable) + agl::kVirtualTableHeader;
    void* pTarget = const_cast<void*>(pLink->pObject);
    return static_cast<const LightExposureParam*>(
        engine::GetCalls().settings_cast(engine::GetVirtual(pTarget, kVirtual_Cast), pTarget, addresses.pLightExposureType));
}

/// The first of the object and its parents that has the value itself, else the last
const LightExposureParam& FindOwner(const LightExposureParam& param, u8 LightExposureParam::*pOwn) {
    const LightExposureParam* pOwner = &param;
    while ((pOwner->*pOwn & agl::utl::kOwnParameterValue) == 0) {
        const LightExposureParam* pParent = GetParent(*pOwner);
        if (pParent == nullptr) break;
        pOwner = pParent;
    }
    return *pOwner;
}

void BindUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void BindStorage(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetStorageBlockLocation(slot), 0);
}

/// The sum starts at zero: the dispatch adds to it
void BindSum(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::ShaderStorageBlock& sum, u32 size) {
    agl::record::ResolveProgram(program.state.lock, program);
    engine::GetCalls().gpu_sum_reset(&sum, &holder, size);
    agl::record::BindBlock(holder, sum, program.GetStorageBlockLocation(slot), 0);
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, agl::TextureSamplerData& sampler) {
    agl::record::BindTexture(holder, program, slot, reinterpret_cast<agl::TextureSampler&>(sampler));
}

void BindValues(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const void* pValues, u64 size) {
    BindUniform(holder, program, slot, agl::GetUniformRing().Allocate(pValues, size));
}

void DispatchOnce(agl::DrawHolder& holder) { nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, 1, 1, 1); }

}  // namespace

void LightExposure::SumA(agl::DrawHolder& holder, const InputA& input) {
    if (mode == 1) return;
    const agl::ShaderProgramVariations& variations = *pProgramA->pVariations;
    const agl::ShaderProgram& program = input.pProjection != nullptr ? *variations.pPrograms : *variations.pDefault;
    agl::record::BindProgram(holder, program);
    const LightExposureParam& param = *pParams->pParam;
    Values values;
    const LightExposureParam& first = FindOwner(param, &LightExposureParam::ownFirstA);
    const LightExposureParam& second = FindOwner(param, &LightExposureParam::ownSecondA);
    for (s32 i = 0; i < 2; ++i) values.first[i] = first.firstA[i], values.second[i] = second.secondA[i];
    values.last = FindOwner(param, &LightExposureParam::ownLastA).lastA;
    values.value = FindOwner(param, &LightExposureParam::ownValueA).valueA;
    BindValues(holder, program, 2, &values, sizeof(values));
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindUniform(holder, program, 1, *input.pEnvBlock);
    BindSum(holder, program, 0, sumA, sizeof(f32));
    BindTexture(holder, program, 0, *input.pDepth);
    BindTexture(holder, program, 1, *input.pShadow);
    BindTexture(holder, program, 2, *input.pLight);
    if (input.pProjection != nullptr) BindTexture(holder, program, 3, *input.pProjection);
    DispatchOnce(holder);
}

void LightExposure::SumB(agl::DrawHolder& holder, const InputB& input) {
    const agl::ShaderProgram& program = *pProgramB->pVariations->GetVariation(static_cast<u32>(std::max(variationB, 0)));
    agl::record::BindProgram(holder, program);
    const LightExposureParam& param = *pParams->pParam;
    Values values;
    const LightExposureParam& first = FindOwner(param, &LightExposureParam::ownFirstB);
    const LightExposureParam& second = FindOwner(param, &LightExposureParam::ownSecondB);
    for (s32 i = 0; i < 2; ++i) values.first[i] = first.firstB[i], values.second[i] = second.secondB[i];
    values.last = FindOwner(param, &LightExposureParam::ownLastB).lastB;
    values.value = FindOwner(param, &LightExposureParam::ownValueB).valueB;
    BindValues(holder, program, 2, &values, sizeof(values));
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindUniform(holder, program, 1, *input.pEnvBlock);
    BindStorage(holder, program, 0, **static_cast<const agl::UniformBlock* const*>(engine::GetAddresses().pSceneStorage));
    BindStorage(holder, program, 1, record);
    BindSum(holder, program, 2, sumB, 4 * sizeof(f32));
    BindTexture(holder, program, 0, *input.pDepth);
    DispatchOnce(holder);
}

void LightExposure::SumC(agl::DrawHolder& holder, const InputC& input) {
    const agl::ShaderProgram& program = *pProgramC->pVariations->pDefault;
    agl::record::BindProgram(holder, program);
    const LightExposureParam& param = *pParams->pParam;
    Values values;
    const LightExposureParam& first = FindOwner(param, &LightExposureParam::ownFirstC);
    const LightExposureParam& second = FindOwner(param, &LightExposureParam::ownSecondC);
    for (s32 i = 0; i < 2; ++i) values.first[i] = first.firstC[i], values.second[i] = second.secondC[i];
    values.last = FindOwner(param, &LightExposureParam::ownLastC).lastC;
    values.value = FindOwner(param, &LightExposureParam::ownValueC).valueC;
    BindValues(holder, program, 1, &values, sizeof(values));
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindSum(holder, program, 0, sumC, sizeof(f32));
    agl::record::Sampler samplers[3] = {agl::record::Sampler(true), agl::record::Sampler(true), agl::record::Sampler(true)};
    constexpr u8 kNearest = 0;
    constexpr u8 kNearestMip = 1;
    for (agl::record::Sampler& sampler : samplers) reinterpret_cast<ShadowTextureSampler&>(sampler.Get()).SetFilter(kNearest, kNearest, kNearestMip);
    for (u32 i = 0; i < 3; ++i) reinterpret_cast<agl::TextureSamplerData&>(samplers[i].Get()).Show(*input.pTextures[i]);
    for (u32 i = 0; i < 3; ++i) samplers[i].Bind(holder, program, i);
    DispatchOnce(holder);
}

void LightExposure::MakeRecord(agl::DrawHolder& holder, agl::TextureSamplerData& texture) {
    const agl::ShaderProgram& program = *pRecordProgram;
    agl::record::BindProgram(holder, program);
    BindTexture(holder, program, 0, texture);
    BindUniform(holder, program, 0, light);
    agl::record::ResolveProgram(program.state.lock, program);
    engine::GetCalls().exposure_record_reset(&record, &holder);
    agl::record::BindBlock(holder, record, program.GetStorageBlockLocation(0), 0);
    DispatchOnce(holder);
}

void LightExposure::AddCube(agl::DrawHolder& holder, const InputB& input) {
    constexpr u16 k2dArray = 3;
    constexpr u32 kGroupShift = 4;
    constexpr u32 kFaceCount = 6;
    const agl::DynamicTextureShape& shape = input.pDepth->shape;
    const s32 lastLevel = static_cast<s32>(shape.levels) - 1;
    const u32 level = static_cast<u32>(cubeLevel < 0 ? 0 : std::min(cubeLevel, lastLevel));
    const u32 width = std::max<u32>(shape.width >> (level & 31u), 1);
    const u32 height = std::max<u32>(shape.height >> (level & 31u), shape.type == k2dArray ? shape.height : 1u);
    const agl::ShaderProgram& program = *pCubeProgram->pVariations->pDefault;
    agl::record::BindProgram(holder, program);
    BindTexture(holder, program, 0, *input.pDepth);
    BindUniform(holder, program, 0, *input.pViewBlock);
    BindUniform(holder, program, 1, *input.pEnvBlock);
    const f32 values[3] = {static_cast<f32>(width), static_cast<f32>(height), static_cast<f32>(level)};
    BindValues(holder, program, 2, values, sizeof(values));
    BindStorage(holder, program, 0, record);
    nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, width >> kGroupShift, height >> kGroupShift, kFaceCount);
}

}  // namespace gsys
