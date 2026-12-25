#include "gsys/gsys_Env.h"
#include "agl/agl_CubeMap.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_EnvViewBlocks.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_LodParam.h"
#include "gsys/gsys_ScreenSpaceShadow.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_View.h"
#include "gsys/gsys_Water.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

#include <cstring>
#include <iterator>
#include <limits>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

// ---- Rendering mode internal helpers ----------------------------------------

template <typename T>
const T& DefaultParam() {
    static const T value{};
    return value;
}

RmModelScene* GetMainScene() {
    return *s_pRmRoot->ppMainScene;
}

void SetCubeProbeMode(agl::env::CubeProbeCopy* pProbe, bool enable) {
    if (enable) {
        pProbe->pManager->facesPerFrame = 1;
        pProbe->flags &= ~agl::env::CubeCopyFlag::kMoves;
    } else {
        pProbe->pManager->facesPerFrame = agl::env::CubeProbeCopy::AllFaces;
        pProbe->flags |= agl::env::CubeCopyFlag::kMoves;
    }
}

void SetCubeProbeLevel(agl::env::CubeProbeCopy* pObj, u32 level) {
    static constexpr f32 kLevelValues[3] = {0.2f, 0.4f, 0.0f};
    const u8 oldLevel = pObj->level;
    pObj->level = static_cast<u8>(level);
    if (level <= 2) pObj->weightFloor = kLevelValues[level];
    if (level != 2 && oldLevel == 2) pObj->weight = pObj->weightFloor;
}

void SetCubeCullFar(RmScene* pScene) {
    RmCubeCull* pCull = GetMainScene()->pCubeCull;
    if (!pCull) return;
    const f32 farDistance = s_pEnvPlayer->renderingMode == RenderingMode::MainField ? 45.0f : 100.0f;
    pCull->farDistance = farDistance;
    RmCubeFar* pCubeFar = pScene->pCubeFar;
    const f32 nearFade = nn::util::Max(farDistance - GetCubeFarFadeRange(pCubeFar->pParamOwner->pNode), 0.0f);
    pCubeFar->nearFade = nearFade;
    pCubeFar->farFade = nn::util::Max(farDistance, nearFade + 0.01f);
}

void SetDepthShadowParams(RmScene* pScene, f32 on, f32 scale) {
    RmModelScene* pMain = GetMainScene();
    if (!pMain) return;
    const f32 depthShadowOff = 1.0f - on;
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_depth_shadow_off", depthShadowOff);
    const f32 depthShadowScale = 1.0f - scale;
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_depth_shadow_scale", depthShadowScale);
    for (s32 i = 0; i < pMain->GetViewCount(); ++i) {
        const RmViewRecord& record = pMain->pViewRecords[static_cast<u32>(i) < pMain->viewRecordCount ? i : 0];
        if (RmViewShadowWords* pWords = record.pShadowHolder->pWords) {
            pWords->scale = depthShadowScale;
            pWords->offset = depthShadowOff;
        }
    }
}

void ClearAverage(MovingAverage& average) {
    average.position = 0;
    average.count = 0;
    average.sum = 0.0f;
    for (s32 i = 0; i < static_cast<s32>(average.capacity); ++i) average.pValues[i] = 0.0f;
    average.mean = 0.0f;
}

void ResetShadingAnalyzer(SceneShadingAnalyzer& analyzer) {
    ClearAverage(analyzer.averageA);
    ClearAverage(analyzer.averageB);
    ClearAverage(analyzer.averageC);
    analyzer.stateFlags |= SceneShadingAnalyzer::State_Restart;
}

void SetLocalShadowFlag(LocalShadowManager* pLocal, LocalManagerFlag flag, u8 value) {
    if (value & 1u) {
        pLocal->flags = pLocal->flags | flag;
    } else {
        pLocal->flags = pLocal->flags & ~flag;
    }
}

// ---- LookAt & light basis helpers -------------------------------------------

constexpr f32 kUnitEpsilon = 9.094947e-14f;
constexpr f32 kRescale = 1.25e-20f;
constexpr f32 kParallelEpsilon = 1.1920929e-7f;
constexpr f32 kIdentity34[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

void UnitXyz(f32 x, f32 y, f32 z, f32& ox, f32& oy, f32& oz) {
    const f32 len = nn::util::Sqrt(z * z + (y * y + x * x));
    if (len <= kUnitEpsilon) {
        ox = oy = oz = 0.0f;
    } else if (len == std::numeric_limits<f32>::infinity()) {
        const f32 sx = x * kRescale, sy = y * kRescale, sz = z * kRescale;
        const f32 inv = 1.0f / nn::util::Sqrt(sz * sz + (sy * sy + sx * sx));
        ox = inv * sx;
        oy = inv * sy;
        oz = inv * sz;
    } else {
        const f32 inv = 1.0f / len;
        ox = inv * x;
        oy = inv * y;
        oz = inv * z;
    }
}

void NegUnit(f32 x, f32 y, f32 z, f32& ox, f32& oy, f32& oz) {
    const f32 len = nn::util::Sqrt(z * z + (x * x + y * y));
    if (len <= kUnitEpsilon) {
        ox = oy = oz = 0.0f;
    } else if (len == std::numeric_limits<f32>::infinity()) {
        const f32 k = -kRescale;
        const f32 sy = y * k, sx = x * k, sz = z * k;
        const f32 inv = 1.0f / nn::util::Sqrt(sz * sz + (sx * sx + sy * sy));
        ox = sx * inv;
        oy = sy * inv;
        oz = sz * inv;
    } else {
        const f32 inv = 1.0f / len;
        ox = inv * (-x);
        oy = inv * (-y);
        oz = inv * (-z);
    }
}

void ViewEye(const f32 m[12], f32 e[3]) {
    for (s32 i = 0; i < 3; ++i) {
        const f32 a = -(m[7] * m[4 + i]);
        const f32 b = a - m[i] * m[3];
        e[i] = (-m[8 + i]) * m[11] + b;
    }
}

void ChooseUp(const f32 d[3], const f32 u[3], f32 out[3]) {
    const f32 kx = d[1] * u[2] - u[1] * d[2];
    const f32 ky = d[2] * u[0] - u[2] * d[0];
    const f32 kz = d[0] * u[1] - u[0] * d[1];
    if (nn::util::Sqrt(kz * kz + (kx * kx + ky * ky)) < kParallelEpsilon) {
        const bool horizontal = nn::util::Sqrt(d[0] * d[0] + d[2] * d[2]) > nn::util::math::fabs(d[1]);
        out[0] = 0.0f;
        out[1] = horizontal ? 1.0f : 0.0f;
        out[2] = horizontal ? 0.0f : 1.0f;
        return;
    }
    out[0] = u[0];
    out[1] = u[1];
    out[2] = u[2];
}

void BuildLookAtView(const f32 eye[3], const f32 at[3], const f32 up[3], f32 out[12]) {
    LookAtInput cam;
    for (s32 i = 0; i < 3; ++i) {
        cam.eye[i] = eye[i];
        cam.at[i] = at[i];
    }
    const f32 ux = up[0], uy = up[1], uz = up[2];
    const f32 len = nn::util::Sqrt(uz * uz + (ux * ux + uy * uy));
    if (len <= kUnitEpsilon) {
        cam.up[0] = cam.up[1] = cam.up[2] = 0.0f;
    } else if (len == std::numeric_limits<f32>::infinity()) {
        const f32 sy = uy * kRescale, sx = ux * kRescale, sz = uz * kRescale;
        const f32 inv = 1.0f / nn::util::Sqrt(sz * sz + (sx * sx + sy * sy));
        cam.up[0] = sx * inv;
        cam.up[1] = sy * inv;
        cam.up[2] = sz * inv;
    } else {
        const f32 inv = 1.0f / len;
        cam.up[0] = ux * inv;
        cam.up[1] = uy * inv;
        cam.up[2] = uz * inv;
    }
    f32 view[12];
    nn::util::CopyMemory(view, kIdentity34, sizeof(view));
    UpdateLookAtCamera(cam, view);
    nn::util::CopyMemory(out, view, sizeof(view));
}

void CopyProjTail(const CascadeFitState& state, f32 lightProj[16]) {
    if (lightProj != nullptr) {
        nn::util::CopyMemory(lightProj, state.proj, sizeof(state.proj));
    }
}

}  // namespace

// ---- Rendering mode & banc shadow settings ----------------------------------

void ResetSunShadowQuality(RmShadowQuality* pQuality, ShadowQualityClass qualityClass) {
    pQuality->qualityClass = qualityClass;
    pQuality->unk60 = 0;
    pQuality->cascadeMargin2 = 1.0f;
    pQuality->unk5c = 1.0f;
    pQuality->unk28 = 0.05f;
    pQuality->unk2c = 0.02f;
    pQuality->cascadeMargin0 = 1.0f;
    pQuality->unk34 = 1.0f;
    pQuality->unk38 = 0.0f;
    pQuality->unk3c = 0.05f;
    pQuality->unk40 = 0.04f;
    pQuality->cascadeMargin1 = 1.0f;
    pQuality->unk48 = 1.0f;
    pQuality->unk4c = 0.0f;
    pQuality->unk50 = 1.0f;
    pQuality->unk54 = 1.0f;
    pQuality->unk70 = 1.0f;
    pQuality->unk74 = 0.0f;
    pQuality->unk6c = pQuality->farMargin + 0.5f;
    pQuality->midSplit = 0.15f;
    pQuality->unk64 = 50.0f;
    pQuality->unk68 = 0.16f;
    pQuality->depthShadowFadeOutEnd = 160.0f;
    pQuality->depthShadowFadeOutStart = 160.0f;
    pQuality->farStartHalf = 100.0f;
}

void CalcEulerRotation(nn::util::MatrixRowMajor4x3f& out, const nn::util::Float3& angles) {
    f32 sx, cx, sy, cy, sz, cz;
    nn::util::SinCos(&sx, &cx, angles.x);
    nn::util::SinCos(&sy, &cy, angles.y);
    nn::util::SinCos(&sz, &cz, angles.z);
    out.m[0][0] = cy * cz;
    out.m[0][1] = sx * sy * cz - cx * sz;
    out.m[0][2] = cx * sy * cz + sx * sz;
    out.m[0][3] = 0.0f;
    out.m[1][0] = cy * sz;
    out.m[1][1] = sx * sy * sz + cx * cz;
    out.m[1][2] = cx * sy * sz - sx * cz;
    out.m[1][3] = 0.0f;
    out.m[2][0] = -sy;
    out.m[2][1] = sx * cy;
    out.m[2][2] = cx * cy;
    out.m[2][3] = 0.0f;
}

void SetExposureEnv(RmScene* pScene, f32 ev, f32 exposureScale, f32 baseExposureScale) {
    RmModelScene* pMain = GetMainScene();
    if (pMain) {
        pScene->ev = ev;
        pScene->exposureScale = exposureScale;
        pScene->baseExposureScale =
            (NN_UTIL_HAS_ANY(pScene->renderFlags, EnvRenderFlag::UseExposureScale)) ? exposureScale : baseExposureScale;
        SceneShadingAnalyzer& analyzer = *pScene->pShadingAnalyzer;
        analyzer.ev = ev;
        if (!NN_UTIL_HAS_ANY(analyzer.fixedFlags, SceneShadingFixedFlag::Ev)) analyzer.fixedEv = ev;
    }
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_exposure", nn::util::Min(ev / 18.0f + 1.0f / 9.0f, 1.0f));
    const s32 viewCount = pMain->GetViewCount();
    for (s32 i = 0; i < viewCount; ++i) {
        RmItem& item = pScene->pItems[static_cast<u32>(i) < pScene->itemCount ? i : 0];
        item.exposure[0] = pScene->baseExposureScale;
        item.exposure[1] = pScene->exposureScale;
        item.exposure[2] = pScene->baseExposureScale / pScene->exposureScale;
        item.exposure[3] = pScene->ev;
    }
}

void ApplySceneBancShadowSetting(RmScene* pScene) {
    const GameBancParamResource* pResource = AcquireGameBancParam(&s_pStageOwner->pResource);
    pScene->pShadowBoxes->Reset();
    pScene->unk15f1 = 0;
    const GameBancParam* pStage = pResource ? pResource->pParam : nullptr;
    if (pStage) {
        const SceneShadowSetting& setting = *pStage->Inherited<&GameBancParam::pSceneShadowSetting>();

        pScene->pScreenSpaceShadow->flags =
            (pScene->pScreenSpaceShadow->flags & ~ScreenSpaceShadowFlag::Enabled) |
            static_cast<ScreenSpaceShadowFlag>(setting.Inherited<&SceneShadowSetting::isEnableScreenSpaceShadow>());
        pScene->pQuality->isIncludeFarActorToShadow =
            setting.Inherited<&SceneShadowSetting::isIncludeFarActorToShadow>();
        pScene->cloudShadowFadeInStart = setting.Inherited<&SceneShadowSetting::cloudShadowFadeInStart>();
        pScene->cloudShadowFadeInRange = setting.Inherited<&SceneShadowSetting::cloudShadowFadeInRange>();
        if (setting.Inherited<&SceneShadowSetting::isEnableStaticDepthShadow>() == 1) {
            pScene->lodFlags = pScene->lodFlags | EnvLodFlag::StaticDepthShadow;
        } else {
            pScene->lodFlags = pScene->lodFlags & ~EnvLodFlag::StaticDepthShadow;
        }
        if (setting.Inherited<&SceneShadowSetting::isEnableStaticLocalDepthShadow>() == 1) {
            pScene->lodFlags = pScene->lodFlags | EnvLodFlag::StaticLocalDepthShadow;
        } else {
            pScene->lodFlags = pScene->lodFlags & ~EnvLodFlag::StaticLocalDepthShadow;
        }
        pScene->isEnableAutoCalcSdShadowAabb = setting.Inherited<&SceneShadowSetting::isEnableAutoCalcSdShadowAabb>();
        pScene->manualStaticDepthShadowAabbMin = setting.Inherited<&SceneShadowSetting::manualStaticDepthShadowAabbMin>();
        pScene->manualStaticDepthShadowAabbMax = setting.Inherited<&SceneShadowSetting::manualStaticDepthShadowAabbMax>();
        pScene->staticDepthShadowOn = setting.Inherited<&SceneShadowSetting::isEnableFadeStaticDepthShadow>();
        LocalShadowManager* pLocal = pScene->pLocalShadow;
        SetLocalShadowFlag(pLocal, LocalManagerFlag::kOverwriteTerrainPolygonOffset,
                           setting.Inherited<&SceneShadowSetting::isOverwriteTerrainPolygonOffset>());
        pLocal->overwritePolygonOffset.w = setting.Inherited<&SceneShadowSetting::terrainPolygonOffsetOffset>();
        pLocal->overwritePolygonOffset.z = setting.Inherited<&SceneShadowSetting::terrainPolygonOffsetScale>();
        SetLocalShadowFlag(pLocal, LocalManagerFlag::kOverwritePolygonOffset, setting.Inherited<&SceneShadowSetting::isOverwritePolygonOffset>());
        pLocal->overwritePolygonOffset.y = setting.Inherited<&SceneShadowSetting::polygonOffsetOffset>();
        pLocal->overwritePolygonOffset.x = setting.Inherited<&SceneShadowSetting::polygonOffsetScale>();
        pLocal->shadowSoftnessRatio = setting.Inherited<&SceneShadowSetting::shadowSoftnessRatio>();
        SetLocalShadowFlag(pLocal, LocalManagerFlag::kDgnLocalDepthAoWithIntensity,
                           setting.Inherited<&SceneShadowSetting::isDgnLocalDepthAoWithIntensity>());
        SetLocalShadowFlag(pLocal, LocalManagerFlag::kJitter, setting.Inherited<&SceneShadowSetting::useJitteringAndBlurAtLds>());

        // The shadow boxes: the groups last to first, each group's items in order.
        const ShadowBoxParamGroup* pGroups = &pStage->Inherited<&GameBancParam::shadowBoxGroups>();
        s32 groupCount = 0;
        for (const ShadowBoxParamGroup* pGroup = pGroups; pGroup; pGroup = pGroup->pNext) ++groupCount;
        for (s32 k = groupCount - 1; k >= 0; --k) {
            const ShadowBoxParamGroup* pGroup = pGroups;
            for (s32 i = 0; i < k; ++i) pGroup = pGroup->pNext;
            if (pGroup->count == 0) continue;
            s32 i = 0;
            do {
                const ShadowBoxParam& item = *pGroup->ppItems[i];
                RmShadowBox box;
                box.value14 = item.Inherited<&ShadowBoxParam::value14>();
                box.value20 = item.Inherited<&ShadowBoxParam::value20>();
                const nn::util::Float3& translation = item.Inherited<&ShadowBoxParam::translation>();
                const nn::util::Float3& angles = item.Inherited<&ShadowBoxParam::rotation>();
                const nn::util::Float3& halfExtent = item.Inherited<&ShadowBoxParam::halfExtent>();
                nn::util::MatrixRowMajor4x3f rotation;
                CalcEulerRotation(rotation, angles);
                const f32 sizeX = halfExtent.x + halfExtent.x;
                const f32 sizeY = halfExtent.y + halfExtent.y;
                const f32 sizeZ = halfExtent.z + halfExtent.z;
                box.matrix.m[0][0] = rotation.m[0][0] * sizeX;
                box.matrix.m[0][1] = rotation.m[0][1] * sizeY;
                box.matrix.m[0][2] = rotation.m[0][2] * sizeZ;
                box.matrix.m[0][3] = translation.x;
                box.matrix.m[1][0] = rotation.m[1][0] * sizeX;
                box.matrix.m[1][1] = rotation.m[1][1] * sizeY;
                box.matrix.m[1][2] = rotation.m[1][2] * sizeZ;
                box.matrix.m[1][3] = translation.y;
                box.matrix.m[2][0] = rotation.m[2][0] * sizeX;
                box.matrix.m[2][1] = rotation.m[2][1] * sizeY;
                box.matrix.m[2][2] = rotation.m[2][2] * sizeZ;
                box.matrix.m[2][3] = translation.z;
                box.extent = halfExtent;
                box.unk60 = 0;
                box.unk64 = 1.0f;
                box.height = 0.0f;
                box.unk6c = -1.0f;
                pScene->pShadowBoxes->AddBox(box);
                ++i;
            } while (i < pGroup->count);
        }

        pScene->pShadowBoxes->fadeTime = pStage->Inherited<&GameBancParam::wetAreaFadeTime>();
        pScene->unk15f1 = pStage->Inherited<&GameBancParam::indirectResolutionFull>();
        pScene->pB00->value = pStage->Inherited<&GameBancParam::b00>();
        pScene->causticsOverride = pStage->Inherited<&GameBancParam::causticsOverride>();
        pScene->causticsFrameCycleOverride = pStage->Inherited<&GameBancParam::causticsFrameCycle>();
        pScene->causticsDirOverride = pStage->Inherited<&GameBancParam::causticsDir>();
    }
    ReleaseGameBancParam(pResource);
}

void ApplySceneRenderingMode(RmScene* pScene) {
    if (!NN_UTIL_HAS_ANY(pScene->renderFlags, EnvRenderFlag::ApplyRenderingMode)) return;
    const RenderingMode mode = s_pEnvPlayer->renderingMode;
    RmModelScene* pMain = GetMainScene();

    if (RmGate968* pGate = pScene->pGate968) {
        pGate->value = 0xff;
        if (RmL2ed8* pObj = pMain->pObj2ed8) pObj->flags |= 2u;
        if (mode == RenderingMode::Unnamed3) pGate->value = 0;
    }
    const f32 isMainField = mode == RenderingMode::MainField ? 1.0f : 0.0f;
    pScene->unkDb4 = isMainField;
    if (RmModelScene* pScene2 = GetMainScene()) {
        pScene2->pObj19c0->densityScale = isMainField;
        pScene2->pObj19c0->unk5c8 = isMainField;
    }

    if (mode == RenderingMode::Dungeon || mode == RenderingMode::Unnamed6) {
        ResetSunShadowQuality(pScene->pQuality, ShadowQualityClass::Class1);
        pScene->pShadingAnalyzer->mode = SceneShadingAnalyzer::Mode::One;
        pMain->pShadowParams->cascadesOn = 0;
    } else if (mode == RenderingMode::Unnamed5) {
        ResetSunShadowQuality(pScene->pQuality, ShadowQualityClass::Class2);
        pScene->pShadingAnalyzer->mode = SceneShadingAnalyzer::Mode::Read;
        pMain->pShadowParams->cascadesOn = 1;
    } else if (mode == RenderingMode::Unnamed4) {
        ResetSunShadowQuality(pScene->pQuality, ShadowQualityClass::Class2);
        pScene->pShadingAnalyzer->mode = SceneShadingAnalyzer::Mode::Read;
        pMain->pShadowParams->cascadesOn = 0;
    } else {
        ResetSunShadowQuality(pScene->pQuality, ShadowQualityClass::Class0);
        pScene->pShadingAnalyzer->mode = SceneShadingAnalyzer::Mode::Read;
        pMain->pShadowParams->cascadesOn = 1;
    }
    pScene->causticsShadowAffectedRatioMax = mode == RenderingMode::Dungeon ? 0.0f : 1.0f;
    pScene->pWaterVolumes->flags = pScene->pWaterVolumes->flags | WaterVolumeObjectFlag::Enabled;
    pScene->isDungeon = mode == RenderingMode::Dungeon ? 1 : 0;

    if (mode == RenderingMode::Viewer || mode == RenderingMode::Unnamed4 || mode == RenderingMode::Unnamed5) {
        pScene->renderFlags = pScene->renderFlags | EnvRenderFlag::Unk20;
    } else {
        pScene->renderFlags = pScene->renderFlags & ~EnvRenderFlag::Unk20;
    }
    agl::env::CubeProbeCopy* pProbe = pScene->pCubeProbe;
    const bool onlyBit20 =
        (pScene->renderFlags & (EnvRenderFlag::Unk20 | EnvRenderFlag::Unk21)) == EnvRenderFlag::Unk20;
    pProbe->flags = (pProbe->flags & ~agl::env::CubeCopyFlag::kAlwaysMoves) | agl::env::CubeCopyFlag::kRestart |
                    (onlyBit20 ? agl::env::CubeCopyFlag::kAlwaysMoves : 0);
    SetCubeProbeMode(pProbe, mode != RenderingMode::Unnamed5);
    SetCubeProbeLevel(pProbe, mode == RenderingMode::Unnamed5 ? 1 : 0);

    const f32 groundAlpha = (mode == RenderingMode::Dungeon || mode == RenderingMode::Unnamed6) ? 1.0f : 0.0f;
    pScene->pSkySource->groundColor = {0.0f, 0.0f, 0.0f, groundAlpha};
    pScene->pSky->groundColor = {0.0f, 0.0f, 0.0f, groundAlpha};

    SetCubeCullFar(pScene);
    SetExposureEnv(pScene, 0.0f, 1.0f, 1.0f);
    pScene->rainExposureRate = 0.0f;
    pScene->blendWeight = 0.0f;
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_cloud_ratio", 1.0f);
    if (!NN_UTIL_HAS_ANY(pScene->flags1178, static_cast<RmSceneFlag1178>(0xcu)))
        SetDepthShadowParams(pScene, 1.0f, 0.0f);

    pMain->pObj1a70->unk1d0 = mode == RenderingMode::Unnamed5 ? 0 : 6;
    pScene->pLocalShadow->stageMode = mode == RenderingMode::Dungeon ? 1 : (mode == RenderingMode::Unnamed6 ? 2 : 0);
    pScene->pLocalShadow->remakesDepthMemory = 1;
    s_pRmGsys->isDungeonMode = (mode == RenderingMode::Dungeon || mode == RenderingMode::Unnamed6) ? 1 : 0;
    ResetShadingAnalyzer(*pScene->pShadingAnalyzer);

    const f32 splitRatio = mode == RenderingMode::Unnamed5 ? 0.01f : 0.1f;
    for (s32 i = 0; i < pMain->GetViewCount(); ++i) {
        RmCascadeOwner* pCascades = pScene->pCascades;
        pCascades->pRecords[static_cast<u32>(i) < pCascades->count ? i : 0].splitRatio = splitRatio;
    }
    if (Ssao* pSsao = pScene->pSsao) pSsao->isOn = mode != RenderingMode::Unnamed5 ? 1 : 0;
    pScene->flagsE2c |= 3u;
    pScene->pB88->flags &= ~1u;
    pScene->pLocalShadow->modeC = 0;
    ApplySceneBancShadowSetting(pScene);
}

// ---- Shadow cascade light basis ---------------------------------------------

void UpdateLookAtCamera(const LookAtInput& cam, f32 outView[12]) {
    const f64 ex = cam.eye[0], ey = cam.eye[1], ez = cam.eye[2];
    const f64 ax = cam.at[0], ay = cam.at[1], az = cam.at[2];
    if (ex == ax && ey == ay && ez == az) return;

    f32 zx, zy, zz;
    UnitXyz(static_cast<f32>(ex - ax), static_cast<f32>(ey - ay), static_cast<f32>(ez - az), zx, zy, zz);

    const f32 ux = cam.up[0], uy = cam.up[1], uz = cam.up[2];
    const f32 cx = uy * zz - uz * zy;
    const f32 cy = uz * zx - ux * zz;
    const f32 cz = ux * zy - uy * zx;
    f32 xx, xy, xz;
    UnitXyz(cx, cy, cz, xx, xy, xz);

    const f32 yx = xz * zy - xy * zz;
    const f32 yy = xx * zz - xz * zx;
    const f32 yz = xy * zx - xx * zy;

    const f64 tx = ex * static_cast<f64>(xx) + (ey * static_cast<f64>(xy) + ez * static_cast<f64>(xz));
    const f64 ty = ez * static_cast<f64>(yz) + (ey * static_cast<f64>(yy) + ex * static_cast<f64>(yx));
    const f64 tz = ex * static_cast<f64>(zx) + (ey * static_cast<f64>(zy) + ez * static_cast<f64>(zz));

    outView[0] = xx;
    outView[1] = xy;
    outView[2] = xz;
    outView[3] = -static_cast<f32>(tx);
    outView[4] = yx;
    outView[5] = yy;
    outView[6] = yz;
    outView[7] = -static_cast<f32>(ty);
    outView[8] = zx;
    outView[9] = zy;
    outView[10] = zz;
    outView[11] = -static_cast<f32>(tz);
}

void BuildLightViewLookAt(f32 out[12], const f32 eye[3], const f32 dir[3], const f32 up[3]) {
    const f32 at[3] = {eye[0] + dir[0], eye[1] + dir[1], eye[2] + dir[2]};
    BuildLookAtView(eye, at, up, out);
}

void CalcCascadeLightBasis(const CascadeFitState& state, f32 lightView[12], f32 lightProj[16],
                           const f32 cameraView[12]) {
    if (lightView != nullptr && (state.fitType & 1u) != 0) {
        const f32* m = state.view;
        f32 c[3], d[3], eye[3], up[3];
        NegUnit(cameraView[8], cameraView[9], cameraView[10], c[0], c[1], c[2]);
        NegUnit(m[8], m[9], m[10], d[0], d[1], d[2]);
        ViewEye(m, eye);
        ChooseUp(d, c, up);
        const f32 at[3] = {d[0] + eye[0], d[1] + eye[1], d[2] + eye[2]};
        BuildLookAtView(eye, at, up, lightView);
    } else if (lightView != nullptr) {
        nn::util::CopyMemory(lightView, state.view, sizeof(state.view));
    }
    CopyProjTail(state, lightProj);
}

void CalcCascadeLightBasisType2(const CascadeFitState& state, f32 lightView[12], f32 lightProj[16],
                                const f32 upVec[3]) {
    if (lightView != nullptr && (state.fitType & 1u) != 0) {
        const f32* m = state.view;
        f32 d[3], eye[3], up[3];
        NegUnit(m[8], m[9], m[10], d[0], d[1], d[2]);
        ViewEye(m, eye);
        ChooseUp(d, upVec, up);
        BuildLightViewLookAt(lightView, eye, d, up);
    } else if (lightView != nullptr) {
        nn::util::CopyMemory(lightView, state.view, sizeof(state.view));
    }
    CopyProjTail(state, lightProj);
}

// ---- The environment's parameter objects ----------------------------------------------------------------------------

const agl::utl::ParameterTypeId EnvParamTypeId{};
const agl::utl::ParameterTypeId GameBancParamTypeId{&engine::pStageParamType, engine::pStageParamTypeVtable};
const agl::utl::ParameterTypeId SceneShadowParamTypeId{};
const agl::utl::ParameterTypeId ShadowCasterTypeId{};

// ---- The environment update -----------------------------------------------------------------------------------------

namespace {

constexpr f32 kSunDirectionFloor = 9.094947e-14f;     // g_83e604ac
constexpr f32 kSunDirectionRescale = 3.1297535e-20f;  // g_83e60ccc
constexpr f32 kSkyFogMax = 0.9999988f;                // g_83e61200

/// The record a view index selects: the index, or record 0 when it is past the count
template <typename T>
T& ViewRecord(T* pRecords, u32 count, u32 viewIndex) {
    return pRecords[count > viewIndex ? viewIndex : 0];
}

/// x when it is not below zero (a NaN kept)
f32 ClampNegativeToZero(f32 x) {
    return x < 0.0f ? 0.0f : x;
}

/// 10^(8a - 7): a colour's scale from its exponent a
f32 ColorScale(f32 exponent) {
    return nn::util::math::pow(10.0f, exponent * 8.0f - 7.0f);
}

/// The water types' fog parameters, groups last to first, each group's in order
template <typename F>
void ForEachWaterFog(const ParamObjGroup<WaterFogParam>& groups, F&& fn) {
    s32 groupCount = 0;
    for (const ParamObjGroup<WaterFogParam>* pGroup = &groups; pGroup; pGroup = pGroup->pNext) ++groupCount;
    for (s32 k = groupCount - 1; k >= 0; --k) {
        const ParamObjGroup<WaterFogParam>* pGroup = &groups;
        for (s32 i = 0; i < k; ++i) pGroup = pGroup->pNext;
        if (pGroup->count == 0) continue;
        s32 i = 0;
        do {
            fn(*pGroup->ppObjs[i]);
            ++i;
        } while (i < static_cast<s32>(pGroup->count));
    }
}

/// The two light slots of each water type: the colour plus the mul colour's complement, each scaled; the main and
/// ambient light attenuation strengths
void SetLightSlots(RmItem* pItem, const ParamObjGroup<WaterFogParam>& waterFogs) {
    ForEachWaterFog(waterFogs, [&](const WaterFogParam& fog) {
        const s32 type = fog.Inherited<&WaterFogParam::type>();
        const nn::util::Float4& color = fog.Inherited<&WaterFogParam::color>();
        const f32 colorScale = ColorScale(color.w);
        const nn::util::Float4& mulColor = fog.Inherited<&WaterFogParam::mulColor>();
        const f32 mulColorScale = ColorScale(mulColor.w);
        // (the type from the file is not range checked)
        nn::util::Float4& slot = pItem->lightSlots[2 * type];
        slot.w = 0.0f;
        slot.x = (1.0f - mulColor.x) * mulColorScale + color.x * colorScale;
        slot.y = (1.0f - mulColor.y) * mulColorScale + color.y * colorScale;
        slot.z = (1.0f - mulColor.z) * mulColorScale + color.z * colorScale;
        nn::util::Float4& slot2 = pItem->lightSlots[2 * type + 1];
        slot2.z = 0.0f;
        slot2.w = 0.0f;
        slot2.x = fog.Inherited<&WaterFogParam::mainLightAttenuationStrength>();
        slot2.y = fog.Inherited<&WaterFogParam::ambientLightAttenuationStrength>();
    });
}

/// The fog record of each water type (an unknown type takes record 0): its colours with their densities 7 - 8a and
/// its scalars
void SetFogRecords(EnvFogRecord records[5], const ParamObjGroup<WaterFogParam>& waterFogs) {
    ForEachWaterFog(waterFogs, [&](const WaterFogParam& fog) {
        const u32 type = static_cast<u32>(fog.Inherited<&WaterFogParam::type>());
        EnvFogRecord& record = records[type < 5 ? type : 0];
        record.mulColor = fog.Inherited<&WaterFogParam::mulColor>();
        record.mulColorDensity = 7.0f - record.mulColor.w * 8.0f;
        record.color = fog.Inherited<&WaterFogParam::color>();
        record.colorDensity = 7.0f - record.color.w * 8.0f;
        record.mieAnisotropy = fog.Inherited<&WaterFogParam::mieAnisotropy>();
        record.emissionColor = fog.Inherited<&WaterFogParam::emissionColor>();
        record.emissionDensity = 7.0f - record.emissionColor.w * 8.0f;
        record.nearDensity = fog.Inherited<&WaterFogParam::nearDensity>();
        record.nearFadeStart = fog.Inherited<&WaterFogParam::nearFadeStart>();
        record.nearFadeEnd = fog.Inherited<&WaterFogParam::nearFadeEnd>();
        record.farDensity = fog.Inherited<&WaterFogParam::farDensity>();
        record.farFadeStart = fog.Inherited<&WaterFogParam::farFadeStart>();
        record.farFadeEnd = fog.Inherited<&WaterFogParam::farFadeEnd>();
    });
}

f32 Clamp01(f32 x) {
    const f32 upper = x > 1.0f ? 1.0f : x;
    return x < 0.0f ? 0.0f : upper;
}

/// A density moved toward the target exponent w in the 10^x domain: -log10(lerp(10^-density, 10^(8w - 7), weight))
f32 BlendDensity(f32 density, f32 targetExponent, f32 weight) {
    const f32 from = nn::util::math::pow(10.0f, -density);
    const f32 to = nn::util::math::pow(10.0f, targetExponent * 8.0f + -7.0f);
    return -nn::util::math::log10((to - from) * weight + from);
}

nn::util::Float4 BlendColor(const nn::util::Float4& from, const nn::util::Float4& to, f32 weight) {
    nn::util::Float4 result;
    result.w = weight * (to.w - from.w) + from.w;
    result.x = (to.x - from.x) * weight + from.x;
    result.y = (to.y - from.y) * weight + from.y;
    result.z = (to.z - from.z) * weight + from.z;
    return result;
}

f32 Lerp(f32 from, f32 to, f32 weight) {
    return (to - from) * weight + from;
}

}  // namespace

/// Takes the stage parameter resource when it exists and its object is a GameBancParam: its reference count goes up.
GameBancParamResource* AcquireStageResource(const StageParamOwner& owner) {
    GameBancParamResource* pResource = owner.pResource;
    if (!pResource) return nullptr;
    if (!pResource->pParam) return nullptr;
    if (!agl::utl::CastParameterObject(pResource->pParam, GameBancParamTypeId)) return nullptr;
    pResource = owner.pResource;
    if (!pResource) return nullptr;
    nn::os::AtomicRef<u32>(pResource->refCount).fetch_add(1);
    return pResource;
}

/// Releases a reference; the last one first queues the resource name's hash for release when the filter accepts it
/// (a zero hash or a full ring queues nothing).
void ReleaseStageResource(GameBancParamResource* pResource, ResourceReleaseQueue* pQueue) {
    nn::os::AtomicRef<u32> refCount(pResource->refCount);
    for (;;) {
        u32 count = refCount.load();
        if (count != 1) {
            if (refCount.compare_exchange_strong(count, count - 1)) return;
            continue;
        }
        if (pQueue->pFilter->Accepts(pResource)) {
            pResource->pName[pResource->nameBufferSize - 1] = '\0';
            const u64 hash = CalcMurmurHash64A(pResource->pName, pResource->pParam->GetNameHashSeed());
            if (hash != 0) {
                nn::os::AtomicRef<s32> head(pQueue->head);
                s32 place = head.load();
                while (static_cast<s32>(static_cast<u32>(place) - static_cast<u32>(nn::os::AtomicRef<s32>(pQueue->tail).load())) <
                       pQueue->capacity) {
                    if (!head.compare_exchange_strong(place, place + 1)) continue;
                    pQueue->pRing[static_cast<u32>(pQueue->capacity - 1) & static_cast<u32>(place)] = hash;
                    break;
                }
            }
        }
        if (refCount.compare_exchange_strong(count, 0)) return;
    }
}

/// A named flag: the first table's value byte, else the second table's value word once its
/// object is ready, else 0. Both tables probe from the key modulo the slot count, wrapping, to an empty slot or the
/// start.
u32 LookUpNamedFlag(const NamedFlagTable& table, u32 flagKey) {
    if (table.pSlots && table.slotCount != 0) {
        const u32 start = flagKey % table.slotCount;
        u32 slot = start;
        for (;;) {
            const u32 key = table.pSlots[static_cast<s32>(slot)].key;
            if (key == flagKey) {
                const u32 index = table.pSlots[static_cast<s32>(slot)].index;
                return table.pValues[static_cast<s32>(index < table.valueCount ? index : 0)].value;
            }
            if (key == 0) break;
            const u32 next = slot + 1;
            slot = static_cast<s32>(next) >= static_cast<s32>(table.slotCount) ? 0 : next;
            if (slot == start) break;
        }
    }
    if (table.pObjectSlots && table.objectSlotCount != 0) {
        const u32 start = flagKey % table.objectSlotCount;
        u32 slot = start;
        for (;;) {
            const NamedFlagSlot& entry = table.pObjectSlots[static_cast<s32>(slot)];
            if (entry.key == 0) return 0;
            if (entry.key == flagKey) {
                const NamedFlagObject& object =
                    table.pObjects[static_cast<s32>(entry.index < table.objectCount ? entry.index : 0)];
                if (object.GetReadyCount() < 1) return 0;
                return *table.pObjects[static_cast<s32>(entry.index < table.objectCount ? entry.index : 0)].pValue;
            }
            const u32 next = slot + 1;
            slot = static_cast<s32>(next) >= static_cast<s32>(table.objectSlotCount) ? 0 : next;
            if (slot == start) return 0;
        }
    }
    return 0;
}

namespace {

/// The per-frame sky: the source copied with the sun direction normalised and the ranges clamped; then its
/// atmosphere update. Returns the source's flags.
RmSkyGroundFlag CopySky(RmScene* pScene, EnvView* pView, u32 viewIndex) {
    const RmSkyGround* pSource = pScene->pSkySource;
    if (!NN_UTIL_HAS_ANY(pSource->flags, RmSkyGroundFlag::Copy)) return pSource->flags;
    RmSkyGround* pSky = pScene->pSky;

    const nn::util::Float3& direction = pSource->sunDirection;
    const f32 length =
        nn::util::math::sqrt(direction.z * direction.z + (direction.y * direction.y + direction.x * direction.x));
    if (length <= kSunDirectionFloor) {
        pSky->sunDirection = {0.0f, 0.0f, 0.0f};
    } else if (length == std::numeric_limits<f32>::infinity()) {
        const f32 x = direction.x * kSunDirectionRescale;
        const f32 y = direction.y * kSunDirectionRescale;
        const f32 z = direction.z * kSunDirectionRescale;
        const f32 inverse = 1.0f / nn::util::math::sqrt(z * z + (y * y + x * x));
        pSky->sunDirection.x = inverse * x;
        pSky->sunDirection.y = inverse * y;
        pSky->sunDirection.z = inverse * z;
    } else {
        const f32 inverse = 1.0f / length;
        pSky->sunDirection.x = inverse * direction.x;
        pSky->sunDirection.y = direction.y * inverse;
        pSky->sunDirection.z = direction.z * inverse;
    }

    pSky->sunColorW = 1.0f;
    pSky->sunColorScale = pSource->sunColorW;
    pSky->sunColor.x = pSource->sunColorScale * pSource->sunColor.x;
    pSky->sunColor.y = pSource->sunColorScale * pSource->sunColor.y;
    pSky->sunColor.z = pSource->sunColorScale * pSource->sunColor.z;
    for (s32 i = 0; i < 7; ++i) pSky->colorKeys[i].color = pSource->colorKeys[i].color;
    pSky->worldAltitude = pSource->worldAltitude;
    pSky->viewDirYOffset = pSource->viewDirYOffset;
    pSky->zenithAngleScale = pSource->zenithAngleScale;
    pSky->colorKeys[6].sunMoonSwitch = pSource->colorKeys[6].sunMoonSwitch;
    pSky->scatterFogNear = pSource->scatterFogNear;
    pSky->scatterFogFar = pSource->scatterFogFar;
    pSky->scatterFogDensity = ClampNegativeToZero(pSource->scatterFogDensity);
    pSky->scatterFogAttenuation = ClampNegativeToZero(pSource->scatterFogAttenuation);
    pSky->scatterFogHorizontal = ClampNegativeToZero(pSource->scatterFogHorizontal);
    pSky->adhocFogColor.x = pSource->adhocFogColor.x;
    pSky->adhocFogColor.y = pSource->adhocFogColor.y;
    pSky->adhocFogColor.z = pSource->adhocFogColor.z;
    pSky->adhocFogNear = pSource->adhocFogNear;
    pSky->adhocFogFar = pSource->adhocFogFar;
    pSky->adhocFogAttenuationGround = ClampNegativeToZero(pSource->adhocFogAttenuationGround);
    pSky->adhocFogColor.w = pScene->baseExposureScale * pScene->cubeMapFogDensityScale * pSource->adhocFogColor.w;
    pSky->adhocFogAttenuationSky = pSource->adhocFogAttenuationSky < 0.5f ? 0.5f : pSource->adhocFogAttenuationSky;
    pSky->adhocFogAttenuationSkyMinScale = ClampNegativeToZero(pSource->adhocFogAttenuationSkyMinScale);
    pSky->amplifierRayleigh = ClampNegativeToZero(pSource->amplifierRayleigh);
    pSky->amplifierMie = ClampNegativeToZero(pSource->amplifierMie);
    const f32 symmetricalPropertyMie = pSource->symmetricalPropertyMie > 1.0f ? 1.0f : pSource->symmetricalPropertyMie;
    pSky->symmetricalPropertyMie = pSource->symmetricalPropertyMie < 0.0f ? 0.0f : symmetricalPropertyMie;

    const EnvCameraRecord& camera = pView->pCameras[0];
    pScene->pSky->UpdateAtmosphere(viewIndex, &pView->pCameras[pView->cameraIndex], camera.camera.nearZ,
                                   camera.camera.farZ);
    return pScene->pSkySource->flags;
}

/// The item's sky fog words: from the sky source when it is copied with fog on and both fog settings set, else the
/// defaults; then the source's atmosphere update
void SetSkyFog(RmScene* pScene, EnvView* pView, RmItem* pItem, u32 viewIndex, RmSkyGroundFlag skyFlags) {
    const RmSkyGround* pSource = pScene->pSkySource;
    constexpr RmSkyGroundFlag FogFlags = RmSkyGroundFlag::Copy | RmSkyGroundFlag::Fog;
    if ((skyFlags & FogFlags) == FogFlags && pSource->pFogSettings->enabledA == 1 &&
        pSource->pFogSettings->enabledB == 1) {
        constexpr f32 Epsilon = 1.1920929e-6f;
        const f32 scale = 1.0f / (pSource->scatterFogFar - pSource->scatterFogNear);
        pItem->scatterFogScale = scale;
        pItem->scatterFogOffset = scale * pSource->scatterFogNear;
        pItem->sunMoonSwitch = pScene->pSkySource->colorKeys[6].sunMoonSwitch;
        pItem->scatterFogHorizontal = ClampNegativeToZero(pSource->scatterFogHorizontal);
        pItem->scatterFogDensity = ClampNegativeToZero(pSource->scatterFogDensity);
        pItem->horizonCosine = pSource->pFogSettings->horizonCosine;
        pItem->scatterFogOppositionScale = pScene->scatterFogOppositionScale;
        pItem->scatterFogAttenuation =
            nn::util::math::fmax(ClampNegativeToZero(pSource->scatterFogAttenuation), Epsilon);
        const f32 scale2 = 1.0f / (pSource->adhocFogFar - pSource->adhocFogNear);
        pItem->adhocFogScale = scale2;
        pItem->adhocFogOffset = scale2 * pSource->adhocFogNear;
        pItem->unk62c = 1.0f;
        pItem->skyFogOn = !NN_UTIL_HAS_ANY(pScene->envFlags, EnvFlag::SkyFogOff) ? 1.0f : 0.0f;
        pItem->adhocFogAttenuationSky = nn::util::math::fmax(pSource->adhocFogAttenuationSky < 0.5f ? 0.5f
                                                             : pSource->adhocFogAttenuationSky, Epsilon);
        pItem->adhocFogAttenuationGround =
            nn::util::math::fmax(ClampNegativeToZero(pSource->adhocFogAttenuationGround), Epsilon);
        const f32 minScale = ClampNegativeToZero(pSource->adhocFogAttenuationSkyMinScale);
        pItem->adhocFogSkyFade = 1.0f - (minScale > kSkyFogMax ? kSkyFogMax : minScale);
        pItem->adhocFogColor = pSource->adhocFogColor;
    } else {
        pItem->sunMoonSwitch = 0.0f;
        pItem->scatterFogOppositionScale = 0.0f;
        pItem->scatterFogDensity = 0.0f;
        pItem->horizonCosine = 0.0f;
        pItem->skyFogOn = 0.0f;
        pItem->unk62c = 0.0f;
        pItem->unk5f0 = {0.0f, 0.0f, 0.0f, 0.0f};
        pItem->scatterFogScale = 5e-4f;
        pItem->scatterFogOffset = 5e-5f;
        pItem->scatterFogAttenuation = 1.0f;
        pItem->scatterFogHorizontal = 1.0f;
        pItem->adhocFogScale = 1.0f;
        pItem->adhocFogOffset = 0.0f;
        pItem->adhocFogAttenuationGround = 1.0f;
        pItem->unk634 = 0.0f;
        pItem->adhocFogAttenuationSky = 1.0f;
        pItem->adhocFogSkyFade = 0.0f;
        pItem->adhocFogColor = {1.0f, 0.0f, 1.0f, 0.0f};
    }
    const EnvCameraRecord& camera = pView->pCameras[0];
    pScene->pSkySource->UpdateAtmosphere(viewIndex, &pView->pCameras[pView->cameraIndex],
                                         camera.camera.nearZ, camera.camera.farZ);
}

const ModelSceneEnvParam& GetEnvParam(const RmScene* pScene) {
    return *pScene->pEnvParamResource->pParam;
}

/// The scalar inputs: scene words copied, an inverse power, a guarded reciprocal, the rain intensity scaled by the
/// clamped frame size
void SetScalarInputs(RmScene* pScene, RmItem* pItem) {
    const ModelSceneEnvParam& param = GetEnvParam(pScene);
    pItem->unk3d0 = pScene->unkD94;
    const f32 dampWidth = pScene->overridesCharaLightDampWidth == 1
                              ? pScene->charaLightDampWidth
                              : param.Inherited<&ModelSceneEnvParam::mainCharaLightDampWidth>();
    pItem->mainCharaLightDampWidth = dampWidth;
    pItem->mainCharaLightDampInverse4 = 1.0f / nn::util::math::pow(dampWidth, 4.0f);
    pItem->localShadowAoRatioToSubChara = pScene->localShadowAoRatioToSubChara;
    pItem->enableCharaLightSpecular = pScene->enableCharaLightSpecular;
    pItem->enableCharaLightSubSpecular = pScene->enableCharaLightSubSpecular;
    if (NN_UTIL_HAS_ANY(pScene->envFlags, EnvFlag::OverrideCharaLightSpecular)) {
        pItem->enableCharaLightSpecular = !NN_UTIL_HAS_ANY(pScene->envFlags, EnvFlag::CharaLightSpecularOn) ? 0.0f
            : 1.0f;
        pItem->enableCharaLightSubSpecular = !NN_UTIL_HAS_ANY(pScene->envFlags, EnvFlag::CharaLightSubSpecularOn)
            ? 0.0f : 1.0f;
    }
    pItem->waterSurface = pScene->pWaterSurface->words;
    for (s32 i = 0; i < 8; ++i) pItem->fluidGrid[i] = pScene->pFluid->gridWords[i];
    const f32 unk90 = pScene->pB90->unk18 * pScene->pB90->unk28;
    pItem->unk90 = unk90;
    pItem->unk94 = static_cast<f64>(unk90) > 1e-5 ? 1.0f / unk90 : 1e6f;
    const f32 frameScale = pScene->baseFrameSize * pScene->resolutionScale * (1.0f / 1080.0f);
    const f32 rainScale = frameScale < 0.5f ? 0.5f : (frameScale > 1.0f ? 1.0f : frameScale);
    pItem->rainExposureRate = pScene->rainExposureRate;
    pItem->humidityWetRatio = pScene->humidityWetRatio;
    pItem->wetOffset = 0.0f;
    pItem->rainFallIntensity = param.Inherited<&ModelSceneEnvParam::rainFallIntensity>() * rainScale;
}

/// The stage section: the light slots of the stage's water fogs, its EnableWaterFogOffset (returned), the height map
/// words at the player's height, and the c10 object's mode bytes from the scene's stage mode
f32 UpdateStage(RmScene* pScene, RmItem* pItem) {
    f32 waterFogOffsetOn = 0.0f;
    GameBancParamResource* pResource = AcquireStageResource(*s_pStageOwner);
    if (!pResource) return waterFogOffsetOn;
    if (const GameBancParam* pStage = pResource->pParam) {
        SetLightSlots(pItem, pStage->Inherited<&GameBancParam::waterFogs>());
        waterFogOffsetOn = pStage->Inherited<&GameBancParam::enableWaterFogOffset>() != 0 ? 1.0f : 0.0f;
        const void* pHeightMapParam = pStage->Inherited<&GameBancParam::pHeightMapParam>();
        u16 layer = 0;
        if (pScene->pFluid) nn::util::CopyMemory(&layer, pScene->pFluid->heightMapLayer, sizeof(layer));
        const f32 playerY = s_pEnvPlayer->position.y;
        CalcHeightMapParams(playerY, &pItem->heightMapParam0, &pItem->heightMapParam1, pHeightMapParam, layer);
        nn::util::Float4 fogParam0, fogParam1;
        CalcHeightMapParamsB(s_pEnvPlayer->position.y, &fogParam0, &fogParam1, pHeightMapParam);
        pScene->pVolumeFog->pContext->heightMapParam0 = fogParam0;
        pScene->pVolumeFog->pContext->heightMapParam1 = fogParam1;

        const u32 tableFlag = LookUpNamedFlag(*s_pNamedFlags, StageModeFlagKey);
        const StageMode& stageMode = pStage->Inherited<&GameBancParam::mode>();
        StageMode mode = pScene->stageMode;
        if (mode == StageMode::FromParam) {
            const u32 mode3 = tableFlag | static_cast<u8>(s_pEnvE898->flags >> EnvE898::StageMode3Bit);
            mode = (mode3 & 1) ? StageMode::Mode3 : stageMode;
        }
        EnvC10* pC10 = pScene->pC10;
        pC10->modeNot1 = mode != StageMode::Mode1;
        pC10->modeIs2 = mode == StageMode::Mode2;
        pC10->modeNot3 = mode != StageMode::Mode3;
        if (!NN_UTIL_HAS_ANY(pScene->envFlags, EnvFlag::C10FromEnv)) {
            pC10->unk2c = static_cast<u8>((static_cast<u64>(pScene->renderFlags) >> EnvRenderFlagBit_C10Unk2c) & 1);
        } else {
            pC10->unk2c = static_cast<u8>((static_cast<u32>(pScene->envFlags) >> EnvFlagBit_C10Value) & 1);
        }
    }
    ReleaseStageResource(pResource, s_pReleaseQueue);
    return waterFogOffsetOn;
}

/// The water fog words move toward the env parameter's water fog by the blend weight; the last two toward 0
void BlendWaterFog(RmScene* pScene, RmItem* pItem) {
    const WaterFogParam& fog = *GetEnvParam(pScene).Inherited<&ModelSceneEnvParam::pWaterFog>();
    const nn::util::Float4& color = fog.Inherited<&WaterFogParam::color>();
    const f32 colorScale = ColorScale(color.w);
    const nn::util::Float4& mulColor = fog.Inherited<&WaterFogParam::mulColor>();
    const f32 mulColorScale = ColorScale(mulColor.w);
    const f32 weight = pScene->blendWeight;
    nn::util::Float4& waterFogColor = pItem->waterFogColor;
    // (x: the colour's part less the current value first, as the engine orders it)
    const f32 deltaX = (1.0f - mulColor.x) * mulColorScale + (color.x * colorScale - waterFogColor.x);
    waterFogColor.x = deltaX * weight + waterFogColor.x;
    waterFogColor.y = Lerp(waterFogColor.y, (1.0f - mulColor.y) * mulColorScale + color.y * colorScale, weight);
    waterFogColor.z = Lerp(waterFogColor.z, (1.0f - mulColor.z) * mulColorScale + color.z * colorScale, weight);
    waterFogColor.w = waterFogColor.w - waterFogColor.w * weight;
    const f32 mainLight = fog.Inherited<&WaterFogParam::mainLightAttenuationStrength>();
    const f32 ambientLight = fog.Inherited<&WaterFogParam::ambientLightAttenuationStrength>();
    pItem->unk178 = pItem->unk178 - pItem->unk178 * pScene->blendWeight;
    pItem->unk17c = pItem->unk17c - pItem->unk17c * pScene->blendWeight;
    pItem->waterFogMainLightAttenuation = Lerp(pItem->waterFogMainLightAttenuation, mainLight, pScene->blendWeight);
    pItem->waterFogAmbientLightAttenuation =
        Lerp(pItem->waterFogAmbientLightAttenuation, ambientLight, pScene->blendWeight);
}

/// Record 4 moves toward the env parameter's water fog: the colours by the weight clamped to [0, 1], the densities
/// in the 10^x domain, the scalars by the weight
void BlendFogRecord(RmScene* pScene, EnvFogRecord& record) {
    const WaterFogParam& fog = *GetEnvParam(pScene).Inherited<&ModelSceneEnvParam::pWaterFog>();
    const nn::util::Float4& mulColor = fog.Inherited<&WaterFogParam::mulColor>();
    const nn::util::Float4& color = fog.Inherited<&WaterFogParam::color>();
    const f32 mieAnisotropy = fog.Inherited<&WaterFogParam::mieAnisotropy>();
    const nn::util::Float4& emissionColor = fog.Inherited<&WaterFogParam::emissionColor>();
    const f32 nearDensity = fog.Inherited<&WaterFogParam::nearDensity>();
    const f32 nearFadeStart = fog.Inherited<&WaterFogParam::nearFadeStart>();
    const f32 nearFadeEnd = fog.Inherited<&WaterFogParam::nearFadeEnd>();
    const f32 farDensity = fog.Inherited<&WaterFogParam::farDensity>();
    const f32 farFadeStart = fog.Inherited<&WaterFogParam::farFadeStart>();
    const f32 farFadeEnd = fog.Inherited<&WaterFogParam::farFadeEnd>();
    const f32 weight = pScene->blendWeight;
    record.mulColor = BlendColor(record.mulColor, mulColor, Clamp01(weight));
    record.mulColorDensity = BlendDensity(record.mulColorDensity, mulColor.w, weight);
    record.color = BlendColor(record.color, color, Clamp01(weight));
    record.colorDensity = BlendDensity(record.colorDensity, color.w, weight);
    record.mieAnisotropy = Lerp(record.mieAnisotropy, mieAnisotropy, weight);
    record.emissionColor = BlendColor(record.emissionColor, emissionColor, Clamp01(weight));
    record.emissionDensity = BlendDensity(record.emissionDensity, emissionColor.w, weight);
    record.nearDensity = Lerp(record.nearDensity, nearDensity, weight);
    record.nearFadeStart = Lerp(record.nearFadeStart, nearFadeStart, weight);
    record.nearFadeEnd = Lerp(record.nearFadeEnd, nearFadeEnd, weight);
    record.farDensity = Lerp(record.farDensity, farDensity, weight);
    record.farFadeStart = Lerp(record.farFadeStart, farFadeStart, weight);
    record.farFadeEnd = Lerp(record.farFadeEnd, farFadeEnd, weight);
}

/// The volume fog words, the ambient switches, and the caustics: the env parameter's colour times the intensities, its
/// directions times the caustics clock over its cycles (the scene can override the direction and cycle)
void SetVolumeFogAndCaustics(RmScene* pScene, RmItem* pItem, f32 waterFogOffsetOn) {
    const ModelSceneEnvParam& param = GetEnvParam(pScene);
    pItem->unk300 = pScene->pWaterVolumes->mainSurfaceHeight;
    pItem->waterFogOffsetOn = waterFogOffsetOn;
    const EnvVolumeFog* pFog = pScene->pVolumeFog;
    pItem->volumeFogWords[0] = pFog->startDistance;
    pItem->volumeFogWords[1] = pFog->endDistance;
    pItem->volumeFogWords[2] = pFog->zPower;
    pItem->volumeFogWords[3] = pFog->resScale.z;
    pItem->volumeFogWords[4] = pFog->resScale.x;
    pItem->volumeFogWords[5] = pFog->resScale.y;
    pItem->volumeFogWords[6] = pFog->resScale.z;
    pItem->volumeFogWords[7] = 0.0f;

    f32 shAmbient;
    if (pScene->inVolume3 == 1) {
        shAmbient = 0.0f;
    } else if (pScene->inVolume1 == 1 || NN_UTIL_HAS_ANY(pScene->flags1178, RmSceneFlag1178::ShAmbient)) {
        shAmbient = 1.0f;
    } else {
        shAmbient = 0.0f;
    }
    pScene->shAmbient = shAmbient;
    pItem->ambientSwitches.x = shAmbient;
    pItem->ambientSwitches.y = pScene->inVolume0 != 0 && pScene->inVolume2 == 0 ? 1.0f : 0.0f;
    pItem->ambientSwitches.w = 0.0f;
    pItem->ambientSwitches.z = pScene->unk14f8;

    nn::util::Float3 causticsDir = param.Inherited<&ModelSceneEnvParam::causticsDir>();
    f32 frameCycle;
    const f32& paramFrameCycle = param.Inherited<&ModelSceneEnvParam::causticsFrameCycle>();
    if (pScene->causticsOverride == 1) {
        causticsDir = pScene->causticsDirOverride;
        frameCycle = static_cast<f32>(pScene->causticsFrameCycleOverride);
    } else {
        frameCycle = paramFrameCycle;
    }
    const nn::util::Float4& causticsColor = param.Inherited<&ModelSceneEnvParam::causticsColor>();
    pItem->causticsColor.x = causticsColor.x * pScene->causticsIntensity;
    pItem->causticsColor.y = causticsColor.y * pScene->causticsIntensity;
    pItem->causticsColor.z = causticsColor.z * pScene->causticsIntensity;
    pItem->causticsColor.w = pScene->causticsShadowAffectedRatio < pScene->causticsShadowAffectedRatioMax
        ? pScene->causticsShadowAffectedRatio : pScene->causticsShadowAffectedRatioMax;
    pItem->causticsReflectionColor.x = causticsColor.x * pScene->causticsReflectionIntensity;
    pItem->causticsReflectionColor.y = causticsColor.y * pScene->causticsReflectionIntensity;
    pItem->causticsReflectionColor.z = causticsColor.z * pScene->causticsReflectionIntensity;
    pItem->causticsReflectionColor.w = causticsColor.w * pScene->causticsReflectionIntensity;
    const f32 phase = pScene->causticsClock / frameCycle;
    pItem->causticsDir.x = phase * causticsDir.x;
    pItem->causticsDir.y = phase * causticsDir.y;
    pItem->causticsDir.z = phase * causticsDir.z;
    pItem->causticsDir.w = param.Inherited<&ModelSceneEnvParam::causticsUvScale>();
    const f32 reflectionPhase = pScene->causticsClock / param.Inherited<&ModelSceneEnvParam::causticsReflectionFrameCycle>();
    const nn::util::Float3& reflectionDir = param.Inherited<&ModelSceneEnvParam::causticsReflectionDir>();
    pItem->causticsReflectionDir.x = reflectionDir.x * reflectionPhase;
    pItem->causticsReflectionDir.y = reflectionDir.y * reflectionPhase;
    pItem->causticsReflectionDir.z = reflectionDir.z * reflectionPhase;
    pItem->causticsReflectionDir.w = param.Inherited<&ModelSceneEnvParam::causticsReflectionUvScale>();
}

/// The wind, the time and the player: the wind clock advances by speed / 120 per frame step, wrapped at 10000
void SetPlayerAndWind(RmScene* pScene, const RmModelScene* pModelScene, RmItem* pItem, const EnvPlayer* pPlayer,
                      f32 playerHeight, f32 playerUnk2ac) {
    pItem->directionalLightBounceScale = pScene->directionalLightBounceScale;
    pItem->skyLightBounceScale = pScene->skyLightBounceScale;
    pItem->windSpeed = pScene->windSpeed;
    pItem->windDirection = pScene->windDirection;
    pItem->ssrIntensityScale = pScene->ssrIntensityScale;
    pItem->timeHours = pScene->timeHours;
    pItem->timeDays = pScene->timeHours * (1.0f / 24.0f);
    const f32 windClock = pScene->windSpeed * (1.0f / 120.0f) * pModelScene->deltaTime + pScene->windClock;
    const f32 wrapped = windClock > 10000.0f ? windClock + -10000.0f : windClock;
    pScene->windClock = wrapped;
    pItem->windClock = wrapped;
    pItem->unkBc = playerUnk2ac;
    pItem->playerPosition = pPlayer->position;
    pItem->playerHeight = playerHeight;
}

/// The shadow, camera and view tail: the static and local depth shadow words, scene flags as 0 / 1, the env
/// parameter's shadow words, the hemisphere colours, the camera position, the sky fog copies; then the sun's view
/// record and the shadow updates, the camera copies into the scene, the ca8 records and the small view blocks
void UpdateShadowsAndView(RmScene* pScene, RmModelScene* pModelScene, EnvView* pView, RmItem* pItem, u32 viewIndex) {
    const ModelSceneEnvParam& param = GetEnvParam(pScene);
    pItem->staticDepthShadowClampMin = pScene->staticDepthShadowClampMin;
    pItem->staticDepthShadowClampMax = pScene->staticDepthShadowClampMax;
    if (const EnvCf8* pCf8 = pModelScene->pCf8) {
        const f32 fadeStart = pCf8->ssaoDistance - param.Inherited<&ModelSceneEnvParam::ssaoDistDampWidth>();
        pItem->ssaoFadeStart = fadeStart < 0.0f ? 0.0f : fadeStart;
        pItem->ssaoFadeEnd = pCf8->ssaoDistance < 0.01f ? 0.01f : pCf8->ssaoDistance;
    }
    pItem->unk218 = !NN_UTIL_HAS_ANY(pScene->renderFlags, EnvRenderFlag::Item218) ? 0.0f : 1.0f;
    pItem->unk21c = !NN_UTIL_HAS_ANY(pScene->renderFlags, EnvRenderFlag::Item21c) ? 0.0f : 1.0f;
    pItem->shadowOffsetViewz = pScene->shadowOffsetViewzFactor
        * param.Inherited<&ModelSceneEnvParam::shadowOffsetViewzScale>();
    pItem->shadowOffsetSkinScale = param.Inherited<&ModelSceneEnvParam::shadowOffsetSkinScale>();
    pItem->localShadowOffset.x = param.Inherited<&ModelSceneEnvParam::localShadowOffsetLightV>();
    pItem->localShadowOffset.y = param.Inherited<&ModelSceneEnvParam::localShadowOffsetLight>();
    pItem->localShadowOffset.z = param.Inherited<&ModelSceneEnvParam::localShadowOffsetPowNL>();
    pItem->localShadowOffset.w = param.Inherited<&ModelSceneEnvParam::localShadowOffsetDepthNrmWeight>();
    const f32* pMargins = ViewRecord(pModelScene->pD60Records, pModelScene->d60RecordCount, viewIndex).pMargins;
    pItem->cascadeMargins = {pMargins[0], pMargins[1], pMargins[2]};

    const f32 endDist = param.Inherited<&ModelSceneEnvParam::staticShadowEndDist>();
    const f32& startDist = param.Inherited<&ModelSceneEnvParam::bakeShadowStartDist>();
    f32 start, end;
    if (pScene->staticDepthShadowOn == 1 && !NN_UTIL_HAS_ANY(pScene->envFlags, EnvFlag::NoStaticShadow)) {
        start = nn::util::math::fmax(startDist, 0.0f);
        end = nn::util::math::fmax(endDist, 1e-7f);
    } else {
        end = 1e-7f;
        start = 0.0f;
    }
    pItem->staticShadow.y = end;
    pItem->staticShadow.z = start;
    pItem->staticShadow.w = end;
    pItem->staticShadow.x = nn::util::math::fmax(start, 0.0f);
    pScene->pLocalShadow->staticShadowEnd = end;

    const LocalShadowManager* pLocal = pScene->pLocalShadow;
    pItem->localShadow[3] = pLocal->storedMapRampHigh;
    pItem->localShadow[4] = pLocal->staticShadowEnd;
    pItem->localShadow[5] = pLocal->staticShadowFadeLength + pLocal->staticShadowEnd;
    pItem->localShadow[0] = pLocal->storedMapFilterSize * (1.0f / 12288.0f);
    pItem->localShadow[1] = pLocal->storedMapFilterSize * (1.0f / 12288.0f);
    pItem->localShadow[2] = pLocal->storedMapRampLow;
    if (!NN_UTIL_HAS_ANY(pScene->lodFlags, EnvLodFlag::StaticLocalDepthShadow) &&
        NN_UTIL_HAS_ANY(pScene->lodFlags, EnvLodFlag::StaticDepthShadow | EnvLodFlag::Unk1)) {
        pItem->localShadow[4] = 0.0f;
        pItem->localShadow[5] = 0.001f;
    }
    pItem->unk80 = pScene->unkEbc;
    if (NN_UTIL_HAS_ANY(pScene->envFlags, EnvFlag::ClearUnk80)) pItem->unk80 = {0.0f, 0.0f, 0.0f, 0.0f};
    pItem->hemisphereColors[0] = pScene->hemisphereColors[0];
    pItem->hemisphereColors[1] = pScene->hemisphereColors[1];
    pItem->cloudShadowFadeInStart = pScene->cloudShadowFadeInStart;
    pItem->cloudShadowFadeInRangeInverse = 1.0f / pScene->cloudShadowFadeInRange;
    pItem->isDungeon = pScene->isDungeon != 0 ? 1.0f : 0.0f;
    pItem->unk260 = pScene->unk1534;
    pItem->unk264 = s_pEnvPlayer->renderingMode == RenderingMode::MainField ? 0.2f : 0.5f;
    pItem->lightColor = pScene->lightColor;
    pItem->noseShadowDeformRatio = pScene->noseShadowDeformRatio;
    const nn::util::Float3& sunDirection = pScene->pSkySource->sunDirection;
    pItem->skySunDirection = {sunDirection.x, sunDirection.y, sunDirection.z, 0.0f};
    const nn::util::MatrixRowMajor4x3f& world = pView->pCameras[0].worldMatrix;
    pItem->cameraPosition = {world.m[0][3], world.m[1][3], world.m[2][3], 1.0f};

    RmShadowQuality* pSun = pScene->pQuality;
    const f32 fadeOutDist = param.Inherited<&ModelSceneEnvParam::dynamicDepthShadowFadeOutDist>();
    const f32 fadeRange =
        nn::util::math::fmax(fadeOutDist + (pSun->depthShadowFadeOutEnd - pSun->depthShadowFadeOutStart), 1.0f);
    pItem->depthShadowFadeScale = 1.0f / fadeRange;
    pItem->depthShadowFadeOffset = (pSun->depthShadowFadeOutEnd - fadeRange) * (1.0f / fadeRange);
    pItem->adhocFogColorBCopy = pItem->adhocFogColor.z;
    pItem->adhocFogDensityCopy = pItem->adhocFogColor.w;
    for (s32 i = 0; i < 8; ++i) pItem->unk430[i] = 0.0f;
    pItem->lastCubeIndex = static_cast<f32>(pModelScene->pCubeCull->count - 1);
    pItem->skyFogCopy[0] = pItem->scatterFogScale;
    pItem->skyFogCopy[1] = pItem->scatterFogOffset;
    pItem->skyFogCopy[2] = pItem->sunMoonSwitch;
    pItem->skyFogCopy[3] = pItem->scatterFogOppositionScale;
    pItem->skyFogCopy[4] = pItem->adhocFogScale;
    pItem->skyFogCopy[5] = pItem->adhocFogOffset;
    pItem->skyFogCopy[6] = pItem->skyFogOn;
    pItem->skyFogCopy[7] = pItem->unk62c;
    pItem->skyFogCopy[8] = pItem->scatterFogAttenuation;
    pItem->skyFogCopy[9] = pItem->scatterFogHorizontal;
    pItem->skyFogCopy[10] = pItem->scatterFogDensity;
    pItem->skyFogCopy[11] = pItem->horizonCosine;
    pItem->skyFogCopy[12] = pItem->adhocFogAttenuationGround;
    pItem->skyFogCopy[13] = pItem->unk634;
    pItem->skyFogCopy[14] = pItem->adhocFogAttenuationSky;
    pItem->skyFogCopy[15] = pItem->adhocFogSkyFade;
    pItem->skyFogCopy[16] = pItem->adhocFogColor.x;
    pItem->skyFogCopy[17] = pItem->adhocFogColor.y;
    pItem->shadowOffset.x = param.Inherited<&ModelSceneEnvParam::shadowOffsetLightV>();
    pItem->shadowOffset.y = param.Inherited<&ModelSceneEnvParam::shadowOffsetLight>();
    pItem->shadowOffset.z = param.Inherited<&ModelSceneEnvParam::shadowOffsetPowNL>();
    pItem->shadowOffset.w = param.Inherited<&ModelSceneEnvParam::shadowOffsetDepthNrmWeight>();
    const EnvVolumeFog* pFog = pScene->pVolumeFog;
    if (pFog->clearsAdhocFog == 1) pItem->adhocFogDensityCopy = 0.0f;
    if (pFog->clearsScatterFog == 1) pItem->skyFogCopy[10] = 0.0f;
    if (EnvB28* pB28 = pModelScene->pB28) pB28->unk2b0 = pFog->unk1276 ^ 1;

    // the sun's view record
    pSun->lightDirection = pScene->lights.pMain->direction;
    EnvSunViewRecord& sunView = ViewRecord(pSun->pViews, pSun->viewCount, viewIndex);
    sunView.focus = ViewRecord(pScene->pB78->pViews, pScene->pB78->viewCount, viewIndex).focus;
    sunView.shadowRatio = 1.0f;
    if (pModelScene->pA58->unk148 == 1) {
        sunView.flags |= EnvSunViewRecord::Flag_Unk1;
    } else {
        sunView.flags &= ~EnvSunViewRecord::Flag_Unk1;
    }

    RmViewRecord& record = ViewRecord(pModelScene->pViewRecords, pModelScene->viewRecordCount, viewIndex);
    const EnvCameraRecord& camera = pView->pCameras[0];
    pSun->UpdateSplit(viewIndex, &camera.camera, &record.occluder,
                      &ViewRecord(pScene->pCascades->pRecords, pScene->pCascades->count, viewIndex),
                      pModelScene->pB28);
    if (!NN_UTIL_HAS_ANY(pScene->renderFlags, EnvRenderFlag::SkipD60Update)) {
        ViewRecord(pModelScene->pD60Records, pModelScene->d60RecordCount, viewIndex).target.SyncSampledView();
    }
    const f32 intensity = pScene->lights.pMain->intensity;
    pScene->pShadingAnalyzer->scaleA = intensity > 1.0f ? 1.0f : intensity;

    // the local light's position: the view's camera, else the item's anchor
    nn::util::Float3 lightPosition;
    if (const sead::Camera* pCamera = record.pCameraHolder->pCamera) {
        lightPosition = pCamera->getWorldPosByMatrix();
    } else {
        const RmItem& item = ViewRecord(pScene->pItems, pScene->itemCount, viewIndex);
        if (item.pLightAnchor) {
            lightPosition = item.pLightAnchor->getPos();
        } else {
            lightPosition = {0.0f, 0.0f, 0.0f};
        }
    }
    pScene->pLocalShadow->Update(pView, viewIndex, &camera.camera, &record.occluder, lightPosition,
                                 pModelScene->deltaTime * 0.5f, pScene->unkEf4);

    // the view camera's words, copied into the scene
    const ViewCamera& viewCamera = camera.camera;
    nn::util::CopyMemory(pScene->cameraSidePlanes, viewCamera.sidePlanes, sizeof(pScene->cameraSidePlanes));
    // (ViewCamera is a sead::Frustum: the scene's reserved words are its corners, inverse view, fovy / aspect / tan
    // words, offset and flag bytes)
    nn::util::CopyMemory(pScene->cameraReserved48, viewCamera.nearCorners, sizeof(viewCamera.nearCorners));
    nn::util::CopyMemory(pScene->cameraReserved48 + sizeof(viewCamera.nearCorners), viewCamera.farCorners,
                         sizeof(viewCamera.farCorners));
    nn::util::CopyMemory(pScene->cameraViewRows, &viewCamera.view, sizeof(pScene->cameraViewRows));
    nn::util::CopyMemory(pScene->cameraReservedD8, &viewCamera.inverseView, sizeof(pScene->cameraReservedD8));
    nn::util::CopyMemory(pScene->cameraViewColumns, &viewCamera.view44, sizeof(pScene->cameraViewColumns));
    nn::util::CopyMemory(pScene->cameraProjection, &viewCamera.projection, sizeof(pScene->cameraProjection));
    nn::util::CopyMemory(pScene->cameraInverseProjection, &viewCamera.inverseProjection,
                         sizeof(pScene->cameraInverseProjection));
    pScene->cameraNearDistance = viewCamera.nearZ;
    pScene->cameraFarDistance = viewCamera.farZ;
    const f32 projectionWords[4] = {viewCamera.fovy, viewCamera.aspect, viewCamera.tanFovy, viewCamera.tanHalfFovy};
    nn::util::CopyMemory(pScene->cameraReserved1d0, projectionWords, sizeof(pScene->cameraReserved1d0));
    pScene->cameraInvTanHalfFovy = viewCamera.invTanHalfFovy;
    pScene->cameraFadeScale = viewCamera.invDepthRange;
    nn::util::CopyMemory(pScene->cameraReserved1e8, &viewCamera.offset, sizeof(pScene->cameraReserved1e8));
    for (s32 i = 0; i < 6; ++i) pScene->cameraWorldBounds.planes[i] = viewCamera.worldPlanes[i];
    pScene->cameraWorldBounds.box = viewCamera.worldBox;
    pScene->cameraReserved268[0] = nn::util::ToUnderlying(viewCamera.flags);
    pScene->cameraReserved268[1] = viewCamera.depthRangeZeroToOne;

    if (EnvCa8* pCa8 = pScene->pCa8) {
        if (RmL1a70* pL1a70 = pModelScene->pObj1a70) {
            ViewRecord(pCa8->pRecords, pCa8->recordCount, viewIndex).unk380 =
                ViewRecord(pL1a70->pRecords, pL1a70->recordCount, viewIndex).unk128;
            pL1a70->flags = (pL1a70->flags & ~(1u << RmL1a70::Flag_Ca8Bit)) |
                            (static_cast<u32>(pCa8->flags & 1) << RmL1a70::Flag_Ca8Bit);
        }
        pCa8->Update(viewIndex);
    }
    pScene->pViewBlocks->Update(pView, &pScene->pBa0->elementBlock, &pScene->pBa0->boundsBlock);
    if (pView->index == 0) GatherEnvLights(pScene->pBa0);
    EnvViewBlocks* pBlocks = pScene->pViewBlocks;
    pBlocks->mutex.Lock();
    for (s32 i = 0; i < pBlocks->blockCount; ++i) pBlocks->ppBlocks[i]->cluster.WriteBlock();
    pBlocks->mutex.Unlock();
}

/// Phase 0: the item
void UpdateItem(RmScene* pScene, RmModelScene* pModelScene, EnvView* pView, u32 viewIndex) {
    pScene->pVolumeFog->Update(pModelScene, pView);
    pScene->pFluid->Update(pModelScene, pView);
    pScene->pWaterSurface->Update(pModelScene, pView);

    const RmSkyGroundFlag skyFlags = CopySky(pScene, pView, viewIndex);
    RmItem* pItem = &ViewRecord(pScene->pItems, pScene->itemCount, viewIndex);
    SetSkyFog(pScene, pView, pItem, viewIndex, skyFlags);

    const EnvPlayer* pPlayer = s_pEnvPlayer;
    const f32 playerHeight = pPlayer->height;
    const f32 playerUnk2ac = pPlayer->unk2ac;
    SetScalarInputs(pScene, pItem);

    SetLightSlots(pItem, GetEnvParam(pScene).Inherited<&ModelSceneEnvParam::waterFogs>());
    const f32 waterFogOffsetOn = UpdateStage(pScene, pItem);

    BlendWaterFog(pScene, pItem);
    EnvFogRecord records[5];
    for (EnvFogRecord& record : records) record.SetDefaults();
    SetFogRecords(records, GetEnvParam(pScene).Inherited<&ModelSceneEnvParam::waterFogs>());
    if (GameBancParamResource* pResource = AcquireStageResource(*s_pStageOwner)) {
        if (const GameBancParam* pStage = pResource->pParam) SetFogRecords(records, pStage->Inherited<&GameBancParam::waterFogs>());
        ReleaseStageResource(pResource, s_pReleaseQueue);
    }
    BlendFogRecord(pScene, records[4]);
    for (s32 i = 0; i < 5; ++i) pScene->pVolumeFog->fogSets[i] = records[i];

    SetVolumeFogAndCaustics(pScene, pItem, waterFogOffsetOn);
    SetPlayerAndWind(pScene, pModelScene, pItem, pPlayer, playerHeight, playerUnk2ac);
    UpdateShadowsAndView(pScene, pModelScene, pView, pItem, viewIndex);
}

/// The "Dm_SY_Ocarina" event: while it runs and the game state says so, the c10 object's event words are set (else
/// cleared, unless it keeps them); the fluid's flag follows the event's name
void CheckOcarinaEvent(RmScene* pScene, const RmModelScene* pModelScene) {
    EnvC10* pC10 = pScene->pC10;
    EnvFluidFlag eventFlag = EnvFluidFlag::None;
    bool keep = NN_UTIL_HAS_ANY(pC10->flags, EnvC10Flag::KeepOcarinaEvent);
    if (s_pEventManager) {
        bool match = false;
        if (const EnvNameString* pName = s_pEventManager->pPlaying) {
            pName->pBuffer[pName->bufferSize - 1] = '\0';
            match = pName->pBuffer == s_pOcarinaEventName ||
                    std::memcmp(pName->pBuffer, "Dm_SY_Ocarina", sizeof("Dm_SY_Ocarina")) == 0;
        }
        const EnvA58* pA58 = pModelScene->pA58;
        if (match && pA58 && pA58->unk10e0 == 1 && pA58->unk268 >= 2.0f) {
            if (!keep) {
                pC10->ocarinaEvent = 1;
                pC10->ocarinaEventRange = 100000.0f;
                pC10->ocarinaEventValue = pA58->ocarinaEventValue;
            }
        } else if (!keep) {
            pC10->ocarinaEvent = 0;
        }
        if (match) eventFlag = EnvFluidFlag::OcarinaEvent;
    } else if (!keep) {
        pC10->ocarinaEvent = 0;
    }
    EnvFluid* pFluid = pScene->pFluid;
    pFluid->flags = (pFluid->flags & ~EnvFluidFlag::OcarinaEvent) | eventFlag;
}

/// Phase 1: the procedural lights, the view record's light set from the light state, the record's split distances
/// (the cascade's split numerator over the caster's divisor, clamped, subtracted from the shadow parameters' values),
/// the scene's LOD distance limit, the view's setup, the Ocarina event
void UpdateLightsAndShadows(RmScene* pScene, RmModelScene* pModelScene, EnvView* pView, u32 viewIndex) {
    RmItem& item = ViewRecord(pScene->pItems, pScene->itemCount, viewIndex);
    UpdateProceduralLights(pScene, pScene->lights, item, viewIndex, s_pEnvPlayer);
    RmViewRecord& record = ViewRecord(pModelScene->pViewRecords, pModelScene->viewRecordCount, viewIndex);
    RmViewShadowWords* pLightSet = record.pShadowHolder->pWords;
    if (pLightSet) {
        if (const EnvLightState* pLight = pScene->lights.pMain) {
            pLightSet->direction = pLight->direction;
            pLightSet->unk0c = 0.0f;
            pLightSet->color.x = pLight->color.x * pLight->intensity;
            pLightSet->color.y = pLight->color.y * pLight->intensity;
            pLightSet->color.z = pLight->color.z * pLight->intensity;
        } else {
            pLightSet->direction = {0.0f, 0.0f, 1.0f};
            pLightSet->unk0c = 0.0f;
            pLightSet->color = {1.0f, 1.0f, 1.0f};
        }
        pLightSet->unk1c = 0.0f;
        pLightSet->unk2c = 1.0f;
        pLightSet->unk48 = pScene->pSkySource->viewDirYOffset;
        pLightSet->unk4c = pScene->pSkySource->zenithAngleScale;
    }
    s_pVfxGsys->UpdateViewBlock(viewIndex, pLightSet, *pView);
    if (pScene->pEf8) UpdateSceneEf8(pScene->pEf8, pModelScene, pView);

    const RmCascadeRecord& cascade = ViewRecord(pScene->pCascades->pRecords, pScene->pCascades->count, viewIndex);
    f32 divisor = cascade.unk7358;
    f32 scale = cascade.splitRatio;
    if (const agl::lyr::Layer* pCameraHolder = record.pCameraHolder) {
        const void* pCasterObj;
        if (const agl::lyr::LayerAttachment* pAttachment = pCameraHolder->GetUsedAttachment()) {
            pCasterObj = pAttachment->pProjection;
        } else {
            pCasterObj = pCameraHolder->pProjection ? pCameraHolder->pProjection : s_pCasterFallback;
        }
        if (pCasterObj) {
            if (const auto* pCaster = static_cast<const EnvShadowCaster*>(
                    agl::utl::CastParameterObject(pCasterObj, ShadowCasterTypeId))) {
                divisor = pCaster->GetUnk30();
                scale = pCaster->GetUnk20();
            }
        }
    }
    const f32 splitLevel = ClampNegativeToZero(cascade.unk7358 / divisor + -1.0f);
    const f32 level = nn::util::math::fmin(splitLevel, 4.0f);
    const f32 margin = pScene->lodSplitMarginScale * level;
    const f32 offset = level * (nn::util::math::fmin(scale, 1.0f) * pScene->lodSplitOffsetScale);
    const RmShadowParams* pParams = pModelScene->pShadowParams;
    record.splitDistances[1] = pParams->splits[1].distance - margin;
    record.splitDistances[0] = pParams->splits[0].distance - offset;
    record.splitDistances[3] = pParams->splits[3].distance - margin;
    record.splitDistances[2] = pParams->splits[2].distance - offset;
    record.splitDistances[5] = pParams->splits[5].distance;
    record.splitDistances[4] = pParams->splits[4].distance;

    const f32 staticOffset = pScene->pLodParamResource->pParam->Inherited<&LodParam::staticOffset>();
    pScene->lodDistanceLimit = -(staticOffset + pScene->lodDistanceOffset) - pScene->lodFovy * splitLevel;
    if (pModelScene->viewSetupFlags & 3) {
        pView->unk4e8 = 6.0f;
        pView->unk4ec = 7.0f;
        pView->setupFlags = (pView->setupFlags & ~EnvViewSetupFlag::ClearedByPhase1) | EnvViewSetupFlag::SetByPhase1;
        pView->RefreshSetup(0, 0, 0, 0, s_pViewSetupA, s_pViewSetupB);
    }
    CheckOcarinaEvent(pScene, pModelScene);
}

/// Phase 2: the frame's two flags from the view state's gated bits and the scene's bytes; fixed flags on the frame's
/// view record; bit 0 of the 0x3280 record the view names cleared
void UpdateFrameFlags(RmScene* pScene, RmModelScene* pModelScene, EnvView* pView, u32 viewIndex) {
    bool unk0 = false;
    bool unk1 = false;
    if (const EnvViewState* pState = pView->pState) {
        if (pState->countA >= 1 && (pState->flagsA & EnvViewState::GateA0))
            unk0 |= (pState->flagsA >> EnvViewState::Value0Bit) & 1;
        if (pState->countB >= 1 && (pState->flagsB & EnvViewState::GateB0))
            unk0 |= (pState->flagsB >> EnvViewState::Value0Bit) & 1;
        if (pState->countA >= 1 && (pState->flagsA & EnvViewState::GateA1))
            unk1 |= (pState->flagsA >> EnvViewState::Value1Bit) & 1;
        if (pState->countB >= 1 && (pState->flagsB & EnvViewState::GateB1))
            unk1 |= (pState->flagsB >> EnvViewState::Value1Bit) & 1;
    }
    EnvFrameFlag flags = pModelScene->flags2ee2;
    if (unk0 && NN_UTIL_HAS_ANY(pScene->renderFlags, EnvRenderFlag::FrameFlagUnk0)) {
        flags = flags | EnvFrameFlag::Unk0;
    } else {
        flags = flags & ~EnvFrameFlag::Unk0;
    }
    if (unk1 || (pScene->unk15f1 & 1) || (pScene->unk15f2 & 1)) {
        flags = flags | EnvFrameFlag::Unk1;
    } else {
        flags = flags & ~EnvFrameFlag::Unk1;
    }
    pModelScene->flags2ee2 = flags;

    EnvFrameViewRecordList* pList = pModelScene->pFrameViewRecords;
    EnvFrameViewRecord& record = ViewRecord(pList->pRecords, pList->recordCount, viewIndex);
    record.flags = (record.flags & ~EnvFrameViewRecordFlag::ClearedByPhase2) | EnvFrameViewRecordFlag::SetByPhase2;
    const s32 index = pView->record3280Index;
    EnvRecord3280& record3280 = pModelScene->pRecords3280[pModelScene->record3280Count > static_cast<u32>(index)
                                                              ? index : 0];
    record3280.flags &= ~1u;
}

}  // namespace

void UpdateSceneEnv(RmScene* pScene, const EnvUpdateArg& arg) {
    RmModelScene* pModelScene = arg.pModelScene;
    EnvView* pView = arg.pView;
    const u32 viewIndex = pView->index;
    switch (arg.phase) {
    case 0:
        UpdateItem(pScene, pModelScene, pView, viewIndex);
        break;
    case 1:
        UpdateLightsAndShadows(pScene, pModelScene, pView, viewIndex);
        break;
    case 2:
        UpdateFrameFlags(pScene, pModelScene, pView, viewIndex);
        break;
    case 3:
        UpdateShadowBoxes(pScene->pShadowBoxes, pModelScene, pView);
        break;
    case 4: {
        const RmItem& item = ViewRecord(pScene->pItems, pScene->itemCount, viewIndex);
        UpdateBa0(pScene->pBa0, pView, item.pLightAnchor, item.pUnk10);
        if (pScene->pC10) pScene->pC10->Update(viewIndex);
        break;
    }
    default:
        break;
    }
}

}  // namespace gsys
