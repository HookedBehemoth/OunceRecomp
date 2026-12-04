#include "agl/agl_ViewFrustumCluster.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_LocalShadow.h"

// The local shadows' lights as elements of the light cluster, after the environment objects' own

namespace gsys {

bool LocalShadowLight::UpdateResolve(const LocalShadowManager& manager) {
    constexpr f32 kLowBlend = 0.3f;
    constexpr f32 kPlainAoOffset = 15.0f;
    enum AoType : s32 { AoType_None = 0, AoType_Normal = 1, AoType_LowBlend = 2, AoType_Full = 3 };

    const bool isOutside = manager.mode == LocalManagerMode::kOutside;
    const bool isOtherMode = manager.mode == LocalManagerMode::kDungeon || manager.mode == LocalManagerMode::kSkipDepth;
    if ((flags & LocalLightFlag::kDrawDepth) == 0) return false;
    if (isOtherMode && (flags & LocalLightFlag::kConfig16) == 0) return false;
    const bool isLowBlend = isOutside && manager.intensityBlend < kLowBlend &&
                            static_cast<u32>(type) <= static_cast<u32>(LocalLightType::kPlainAoLast);
    const bool isFullBox = isOutside && manager.intensityBlend == 0.0f && type == LocalLightType::kNoJitter;
    const bool isWindLight = (flags & LocalLightFlag::kWindBias) != 0;
    const bool isOverridden = manager.windMode == LocalWindMode::kOn && isWindLight && (manager.windIntensityPath & 1) != 0 &&
                              ((manager.downwardLight & 1) != 0 || manager.directionBlendUp != 0.0f);

    AoType ao = AoType_None;
    const bool wantsAo = isOtherMode || isLowBlend || isFullBox ||
                         (!(manager.intensityBlend <= 0.0f) && type != LocalLightType::kNoAo);
    const bool hasAo = wantsAo && !(aoStrength <= 0.0f);
    if (hasAo) ao = isFullBox || isOverridden ? AoType_Full : isLowBlend ? AoType_LowBlend : AoType_Normal;

    f32 strength = distanceFade * intensity * unk7c4;
    if (manager.windMode != 0 && isWindLight) strength = manager.unkAc0 * strength;
    const f32 shadow = isOutside && (manager.isSunOn & 1) != 0 ? strength : 0.0f;
    if (!hasAo && shadow <= 0.0f) return false;

    const f32 size = static_cast<f32>(mapSize);
    const auto& inverseView = manager.pCullCamera->inverseView.m;
    cullCameraPosition = {inverseView[0][3], inverseView[1][3], inverseView[2][3]};
    pcfType = configPcfType;
    unk848 = manager.unkC28;
    shadowPcfOffset = configPcfOffset / size;
    aoPcfOffset = !hasAo ? 0.0f : isLowBlend ? kPlainAoOffset / size : configPcfOffset / size;
    shadowAlpha = shadow;
    aoScale = hasAo ? aoStrength * strength : 0.0f;
    aoType = ao;
    glass = (flags & LocalLightFlag::kNegativeSign) != 0 ? -1.0f : 0.0f;
    if ((flags & LocalLightFlag::kPositiveSign) != 0) glass = 1.0f;
    return true;
}

void LocalShadowLight::WriteTextureHandle() {
    constexpr usize kMapOffset = 0x100;
    WriteLocalShadowHandle(reinterpret_cast<u8*>(this) + kMapOffset);
}

s32 LocalShadowLight::GetBlockData(EnvObjectBlockData& data) {
    constexpr usize kVirtual_GetBlockData = 19;
    return engine::CallVirtual<s32>("env_object_block_data", kVirtual_GetBlockData, this, &data);
}

void EnvBa0::WriteLight(LocalShadowLight& light, const LocalShadowManager& manager) {
    light.pTextureHandle = nullptr;
    if (!light.UpdateResolve(manager)) return;
    const EnvObjectElement element{};
    const EnvObjectBounds bounds{};
    EnvObjectBlockData data{&element, &bounds};
    const s32 count = light.GetBlockData(data);
    if (count <= 0) return;
    const s32 index = elementCount;
    elementCount += count;
    if (index >= pElements->capacity) return;

    EnvObjectElement& out = pElements->elements[index];
    out = *data.pElement;
    pBounds[index] = *data.pBounds;
    constexpr s32 kTextureHandle = 0x50;   // in the element
    light.pTextureHandle = reinterpret_cast<u64*>(out.data + kTextureHandle);
    if ((light.state & LocalLightState::kHandleKept) == 0) light.WriteTextureHandle();
    pCluster->AddObject(0, static_cast<u32>(index), pBounds[index].sphere, true);
}

void EnvBa0::WriteLights(u32 viewIndex, LocalShadowManager& localShadow) {
    const View& view = pViews[viewIndex < viewCount ? viewIndex : 0];
    if (view.pCamera == nullptr || viewIndex != 0 || view.pProjection == nullptr) return;
    nn::os::LockMutex(&localShadow.mutex);
    for (s32 i = 0; i < localShadow.activeLightCount; ++i) WriteLight(*localShadow.ppActiveLights[i]->pLight, localShadow);
    nn::os::UnlockMutex(&localShadow.mutex);
    pElements->count = static_cast<u32>(elementCount);
    boundsBlock.FlushElement(0);
}

}  // namespace gsys
