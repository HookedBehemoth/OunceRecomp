#include <cfloat>
#include "agl/agl_Draw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_Math.h"
#include <cstring>

#include "gsys/gsys_LocalShadow.h"

namespace gsys {

namespace {

constexpr f32 kSphereRadius = 0.3f;              // the block's sphere radius
constexpr f32 kRangeExtendDampEnd = 0.001f;      // the height damp end with kRangeExtend (the start 0)

}  // namespace

bool LocalShadowManager::KeepsMap(const LocalShadowLight& light) const {
    return mode == LocalManagerMode::kSkipDepth && light.type == LocalLightType::kSkipDepth &&
           (light.flags & LocalLightFlag::kDepthSkip21) != 0 &&
               !NN_UTIL_HAS_ANY(light.state, LocalLightState::kDepthPending);
}

/// The casters' bias pair: the override settings', the light's own, or the manager's
const nn::util::Float2& LocalShadowManager::GetCasterBias(const LocalShadowLight& light) const {
    if (overridesOn == 1 && (overridesPolygonOffset & 1) != 0 && (light.flags & LocalLightFlag::kTakesOverrides) != 0)
        return overridePolygonOffset;
    return (light.flags & LocalLightFlag::kOwnBias) != 0 ? light.ownBias : defaultBias;
}

const LocalShadowResolveProgram* SelectLocalShadowResolveProgram(const LocalShadowManager& manager,
                                                                 const LocalShadowLight& light) {
    const LocalShadowResolveProgramSet& set = *manager.pResolvePrograms->pSet;
    const auto stride = [&set](u32 option) -> s32 {
        return set.pOptions[option < set.optionCount ? option : 0u].stride;
    };
    const bool jitter = NN_UTIL_HAS_ANY(manager.flags, LocalManagerFlag::kJitter) &&
        light.type != LocalLightType::kNoJitter;
    s32 variation = light.pcfType * stride(0);
    if (light.glass != 0.0f) variation += stride(1);
    if (jitter) variation += stride(2);
    if (light.shadowAlpha > 0.0f) variation += stride(3);
    variation += light.aoType * stride(4);
    if ((light.flags & LocalLightFlag::kPixelDistFadeout) != 0) variation += stride(5);
    if (variation <= 0) return set.pProgram0;
    const u32 index = static_cast<u32>(variation - 1);
    return &set.pVariations[index < set.variationCount ? index : 0u];
}

void FillLocalShadowLightValues(LocalShadowBlock* pBlock, const LocalShadowLight& light) {
    LocalShadowBlock& block = *pBlock;
    block.shadowMatrix = light.shadowMatrix;
    block.spherePosition = light.spherePosition;
    block.sphereRadius = kSphereRadius;
    block.shadowPcfOffset[0] = block.shadowPcfOffset[1] = light.shadowPcfOffset;
    block.aoPcfOffset[0] = block.aoPcfOffset[1] = light.aoPcfOffset;
    if ((light.flags & LocalLightFlag::kRangeExtend) != 0) {
        block.heightDampStart = 0.0f;
        block.heightDampEnd = kRangeExtendDampEnd;
    } else {
        block.heightDampStart = light.heightDampStart;
        block.heightDampEnd = light.heightDampEnd;
    }
    block.shadowAlpha = light.shadowAlpha;
    block.glass = light.glass;
    block.boxMinY = light.box.min.y;
    block.boxMaxY = light.box.max.y;
    block.aoUpperDamp[0] = light.aoUpperDamp[0];
    block.aoUpperDamp[1] = light.aoUpperDamp[1];
    block.fadeOutStart = light.fadeOutStart;
    block.fadeOutEnd = light.fadeOutEnd;
    block.aoScale = light.aoScale;
}

}  // namespace gsys
