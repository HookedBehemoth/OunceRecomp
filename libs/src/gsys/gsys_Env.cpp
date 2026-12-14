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
    const f32 farDistance = s_pRmGraphicsState->renderingMode == RenderingMode::MainField ? 45.0f : 100.0f;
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

void SetLocalShadowFlag(LocalShadowManager* pLocal, u32 flag, u8 value) {
    if (value & 1u) {
        pLocal->flags |= flag;
    } else {
        pLocal->flags &= ~flag;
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
    pQuality->unk6c = pQuality->unkC0 + 0.5f;
    pQuality->unkDc = 0.15f;
    pQuality->unk64 = 50.0f;
    pQuality->unk68 = 0.16f;
    pQuality->depthShadowFadeOutEnd = 160.0f;
    pQuality->depthShadowFadeOutStart = 160.0f;
    pQuality->unkB8 = 100.0f;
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

void SetExposureEnv(RmScene* pScene, f32 ev, f32 exposureDac, f32 exposureDb0) {
    RmModelScene* pMain = GetMainScene();
    if (pMain) {
        pScene->ev = ev;
        pScene->exposureDac = exposureDac;
        pScene->exposureDb0 = (pScene->renderFlags & RmScene::RenderFlag_UseExposureScale) ? exposureDac : exposureDb0;
        SceneShadingAnalyzer& analyzer = *pScene->pShadingAnalyzer;
        analyzer.ev = ev;
        if (!(analyzer.fixedFlags & SceneShadingAnalyzer::Fixed_Ev)) analyzer.fixedEv = ev;
    }
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_exposure", nn::util::Min(ev / 18.0f + 1.0f / 9.0f, 1.0f));
    const s32 viewCount = pMain->GetViewCount();
    for (s32 i = 0; i < viewCount; ++i) {
        RmItem& item = pScene->pItems[static_cast<u32>(i) < pScene->itemCount ? i : 0];
        item.exposure[0] = pScene->exposureDb0;
        item.exposure[1] = pScene->exposureDac;
        item.exposure[2] = pScene->exposureDb0 / pScene->exposureDac;
        item.exposure[3] = pScene->ev;
    }
}

void ApplySceneBancShadowSetting(RmScene* pScene) {
    const GameBancParamResource* pResource = AcquireGameBancParam(&s_pStageOwner->pResource);
    pScene->pShadowBoxes->Reset();
    pScene->unk15f1 = 0;
    const GameBancParam* pStage = pResource ? pResource->pParam : nullptr;
    if (pStage) {
        const SceneShadowSetting& setting = *pStage->GetSceneShadowSetting();

        pScene->pScreenSpaceShadow->flags =
            static_cast<u8>((pScene->pScreenSpaceShadow->flags & ~1u) | setting.GetIsEnableScreenSpaceShadow());
        pScene->pQuality->unk8a = setting.GetIsIncludeFarActorToShadow();
        pScene->cloudShadowFadeInStart = setting.GetCloudShadowFadeInStart();
        pScene->cloudShadowFadeInRange = setting.GetCloudShadowFadeInRange();
        if (setting.GetIsEnableStaticDepthShadow() == 1) {
            pScene->lodFlags |= 1u;
        } else {
            pScene->lodFlags &= ~1u;
        }
        if (setting.GetIsEnableStaticLocalDepthShadow() == 1) {
            pScene->lodFlags |= 4u;
        } else {
            pScene->lodFlags &= ~4u;
        }
        pScene->isEnableAutoCalcSdShadowAabb = setting.GetIsEnableAutoCalcSdShadowAabb();
        pScene->manualStaticDepthShadowAabbMin = setting.GetManualStaticDepthShadowAabbMin();
        pScene->manualStaticDepthShadowAabbMax = setting.GetManualStaticDepthShadowAabbMax();
        pScene->staticDepthShadowOn = setting.GetIsEnableFadeStaticDepthShadow();
        LocalShadowManager* pLocal = pScene->pLocalShadow;
        SetLocalShadowFlag(pLocal, LocalManagerFlag::kOverwriteTerrainPolygonOffset,
                           setting.GetIsOverwriteTerrainPolygonOffset());
        pLocal->overwritePolygonOffset.w = setting.GetTerrainPolygonOffsetOffset();
        pLocal->overwritePolygonOffset.z = setting.GetTerrainPolygonOffsetScale();
        SetLocalShadowFlag(pLocal, LocalManagerFlag::kOverwritePolygonOffset, setting.GetIsOverwritePolygonOffset());
        pLocal->overwritePolygonOffset.y = setting.GetPolygonOffsetOffset();
        pLocal->overwritePolygonOffset.x = setting.GetPolygonOffsetScale();
        pLocal->shadowSoftnessRatio = setting.GetShadowSoftnessRatio();
        SetLocalShadowFlag(pLocal, LocalManagerFlag::kDgnLocalDepthAoWithIntensity,
                           setting.GetIsDgnLocalDepthAoWithIntensity());
        SetLocalShadowFlag(pLocal, LocalManagerFlag::kJitter, setting.GetUseJitteringAndBlurAtLds());

        // The shadow boxes: the groups last to first, each group's items in order.
        const ShadowBoxParamGroup* pGroups = pStage->GetShadowBoxGroups();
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
                box.value14 = item.GetValue14();
                box.value20 = item.GetValue20();
                const nn::util::Float3& translation = item.GetTranslation();
                const nn::util::Float3& angles = item.GetRotation();
                const nn::util::Float3& halfExtent = item.GetHalfExtent();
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

        pScene->pShadowBoxes->fadeTime = pStage->GetUnkE8();
        pScene->unk15f1 = pStage->GetUnk15f1();
        pScene->pB00->value = pStage->GetB00();
        pScene->causticsOverride = pStage->GetCausticsOverride();
        pScene->causticsFrameCycleOverride = pStage->GetCausticsFrameCycle();
        pScene->causticsDirOverride = pStage->GetCausticsDir();
    }
    ReleaseGameBancParam(pResource);
}

void ApplySceneRenderingMode(RmScene* pScene) {
    if (!(pScene->renderFlags & RmScene::RenderFlag_ApplyRenderingMode)) return;
    const RenderingMode mode = s_pRmGraphicsState->renderingMode;
    RmModelScene* pMain = GetMainScene();

    if (RmGate968* pGate = pScene->pGate968) {
        pGate->value = 0xff;
        if (RmL2ed8* pObj = pMain->pObj2ed8) pObj->flags |= 2u;
        if (mode == RenderingMode::Unnamed3) pGate->value = 0;
    }
    const f32 unkDb4 = mode == RenderingMode::MainField ? 1.0f : 0.0f;
    pScene->unkDb4 = unkDb4;
    if (RmModelScene* pScene2 = GetMainScene()) {
        pScene2->pObj19c0->unk5c4 = unkDb4;
        pScene2->pObj19c0->unk5c8 = unkDb4;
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
    pScene->unkDc8 = mode == RenderingMode::Dungeon ? 0.0f : 1.0f;
    pScene->pWaterVolumes->flags |= WaterVolumeObject::Flag_Enabled;
    pScene->isDungeon = mode == RenderingMode::Dungeon ? 1 : 0;

    if (mode == RenderingMode::Viewer || mode == RenderingMode::Unnamed4 || mode == RenderingMode::Unnamed5) {
        pScene->renderFlags |= RmScene::RenderFlag_Bit20;
    } else {
        pScene->renderFlags &= ~RmScene::RenderFlag_Bit20;
    }
    agl::env::CubeProbeCopy* pProbe = pScene->pCubeProbe;
    const bool onlyBit20 = (pScene->renderFlags & RmScene::RenderFlag_Bits20And21) == RmScene::RenderFlag_Bit20;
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
    if (!(pScene->flags1178 & 0xcu)) SetDepthShadowParams(pScene, 1.0f, 0.0f);

    pMain->pObj1a70->unk1d0 = mode == RenderingMode::Unnamed5 ? 0 : 6;
    pScene->pLocalShadow->unkC04 = mode == RenderingMode::Dungeon ? 1 : (mode == RenderingMode::Unnamed6 ? 2 : 0);
    pScene->pLocalShadow->unkC00 = 1;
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

const s32& WaterFogParam::GetType() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::type, &WaterFogParam::ownType, EnvParamTypeId);
}
const nn::util::Float4& WaterFogParam::GetColor() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::color, &WaterFogParam::ownColor, EnvParamTypeId);
}
const nn::util::Float4& WaterFogParam::GetMulColor() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::mulColor, &WaterFogParam::ownMulColor, EnvParamTypeId);
}
const nn::util::Float4& WaterFogParam::GetEmissionColor() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::emissionColor, &WaterFogParam::ownEmissionColor,
                                       EnvParamTypeId);
}
const f32& WaterFogParam::GetAmbientLightAttenuationStrength() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::ambientLightAttenuationStrength,
                                       &WaterFogParam::ownAmbientLightAttenuationStrength, EnvParamTypeId);
}
const f32& WaterFogParam::GetFarDensity() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::farDensity, &WaterFogParam::ownFarDensity, EnvParamTypeId);
}
const f32& WaterFogParam::GetFarFadeEnd() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::farFadeEnd, &WaterFogParam::ownFarFadeEnd, EnvParamTypeId);
}
const f32& WaterFogParam::GetFarFadeStart() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::farFadeStart, &WaterFogParam::ownFarFadeStart,
                                       EnvParamTypeId);
}
const f32& WaterFogParam::GetMainLightAttenuationStrength() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::mainLightAttenuationStrength,
                                       &WaterFogParam::ownMainLightAttenuationStrength, EnvParamTypeId);
}
const f32& WaterFogParam::GetMieAnisotropy() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::mieAnisotropy, &WaterFogParam::ownMieAnisotropy,
                                       EnvParamTypeId);
}
const f32& WaterFogParam::GetNearDensity() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::nearDensity, &WaterFogParam::ownNearDensity,
                                       EnvParamTypeId);
}
const f32& WaterFogParam::GetNearFadeEnd() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::nearFadeEnd, &WaterFogParam::ownNearFadeEnd,
                                       EnvParamTypeId);
}
const f32& WaterFogParam::GetNearFadeStart() const {
    return agl::utl::GetInheritedValue(this, &WaterFogParam::nearFadeStart, &WaterFogParam::ownNearFadeStart,
                                       EnvParamTypeId);
}

#define GSYS_ENV_PARAM_GETTER(Type, Getter, field, own)                                                         \
    const Type& ModelSceneEnvParam::Getter() const {                                                            \
        return agl::utl::GetInheritedValue(this, &ModelSceneEnvParam::field, &ModelSceneEnvParam::own,          \
                                           EnvParamTypeId);                                                     \
    }

const ParamObjGroup<WaterFogParam>& ModelSceneEnvParam::GetWaterFogs() const {
    return agl::utl::GetInheritedValue(this, &ModelSceneEnvParam::waterFogs, &ModelSceneEnvParam::ownWaterFogs,
                                       EnvParamTypeId);
}
const WaterFogParam* ModelSceneEnvParam::GetWaterFog() const {
    return agl::utl::GetInheritedValue(this, &ModelSceneEnvParam::pWaterFog, &ModelSceneEnvParam::ownWaterFog,
                                       EnvParamTypeId);
}
GSYS_ENV_PARAM_GETTER(f32, GetMainCharaLightDampWidth, mainCharaLightDampWidth, ownMainCharaLightDampWidth)
GSYS_ENV_PARAM_GETTER(nn::util::Float4, GetCausticsColor, causticsColor, ownCausticsColor)
GSYS_ENV_PARAM_GETTER(f32, GetCausticsUvScale, causticsUvScale, ownCausticsUvScale)
GSYS_ENV_PARAM_GETTER(f32, GetCausticsReflectionUvScale, causticsReflectionUvScale, ownCausticsReflectionUvScale)
GSYS_ENV_PARAM_GETTER(f32, GetCausticsFrameCycle, causticsFrameCycle, ownCausticsFrameCycle)
GSYS_ENV_PARAM_GETTER(nn::util::Float3, GetCausticsDir, causticsDir, ownCausticsDir)
GSYS_ENV_PARAM_GETTER(f32, GetCausticsReflectionFrameCycle, causticsReflectionFrameCycle,
                      ownCausticsReflectionFrameCycle)
GSYS_ENV_PARAM_GETTER(nn::util::Float3, GetCausticsReflectionDir, causticsReflectionDir, ownCausticsReflectionDir)
GSYS_ENV_PARAM_GETTER(f32, GetSsaoDistDampWidth, ssaoDistDampWidth, ownSsaoDistDampWidth)
GSYS_ENV_PARAM_GETTER(f32, GetStaticShadowEndDist, staticShadowEndDist, ownStaticShadowEndDist)
GSYS_ENV_PARAM_GETTER(f32, GetBakeShadowStartDist, bakeShadowStartDist, ownBakeShadowStartDist)
GSYS_ENV_PARAM_GETTER(f32, GetShadowOffsetLightV, shadowOffsetLightV, ownShadowOffsetLightV)
GSYS_ENV_PARAM_GETTER(f32, GetShadowOffsetLight, shadowOffsetLight, ownShadowOffsetLight)
GSYS_ENV_PARAM_GETTER(f32, GetShadowOffsetPowNL, shadowOffsetPowNL, ownShadowOffsetPowNL)
GSYS_ENV_PARAM_GETTER(f32, GetShadowOffsetDepthNrmWeight, shadowOffsetDepthNrmWeight, ownShadowOffsetDepthNrmWeight)
GSYS_ENV_PARAM_GETTER(f32, GetShadowOffsetViewzScale, shadowOffsetViewzScale, ownShadowOffsetViewzScale)
GSYS_ENV_PARAM_GETTER(f32, GetShadowOffsetSkinScale, shadowOffsetSkinScale, ownShadowOffsetSkinScale)
GSYS_ENV_PARAM_GETTER(f32, GetLocalShadowOffsetLightV, localShadowOffsetLightV, ownLocalShadowOffsetLightV)
GSYS_ENV_PARAM_GETTER(f32, GetLocalShadowOffsetLight, localShadowOffsetLight, ownLocalShadowOffsetLight)
GSYS_ENV_PARAM_GETTER(f32, GetLocalShadowOffsetPowNL, localShadowOffsetPowNL, ownLocalShadowOffsetPowNL)
GSYS_ENV_PARAM_GETTER(f32, GetLocalShadowOffsetDepthNrmWeight, localShadowOffsetDepthNrmWeight,
                      ownLocalShadowOffsetDepthNrmWeight)
GSYS_ENV_PARAM_GETTER(f32, GetDynamicDepthShadowFadeOutDist, dynamicDepthShadowFadeOutDist,
                      ownDynamicDepthShadowFadeOutDist)
GSYS_ENV_PARAM_GETTER(f32, GetRainFallIntensity, rainFallIntensity, ownRainFallIntensity)

#undef GSYS_ENV_PARAM_GETTER

const ParamObjGroup<WaterFogParam>& GameBancParam::GetWaterFogs() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::waterFogs, &GameBancParam::ownWaterFogs,
                                       GameBancParamTypeId);
}
const u8& GameBancParam::GetUnk346() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::unk346, &GameBancParam::ownUnk346, GameBancParamTypeId);
}
const void* GameBancParam::GetHeightMapParam() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::pHeightMapParam, &GameBancParam::ownHeightMapParam,
                                       GameBancParamTypeId);
}
const StageMode& GameBancParam::GetMode() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::mode, &GameBancParam::ownMode, GameBancParamTypeId);
}

const SceneShadowSetting* GameBancParam::GetSceneShadowSetting() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::pSceneShadowSetting,
                                       &GameBancParam::ownSceneShadowSetting, GameBancParamTypeId);
}
const ShadowBoxParamGroup* GameBancParam::GetShadowBoxGroups() const {
    return &agl::utl::GetInheritedValue(this, &GameBancParam::shadowBoxGroups, &GameBancParam::ownShadowBoxGroups,
                                        GameBancParamTypeId);
}
const f32& GameBancParam::GetUnkE8() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::unkE8, &GameBancParam::ownUnkE8, GameBancParamTypeId);
}
const u8& GameBancParam::GetUnk15f1() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::unk15f1, &GameBancParam::ownUnk15f1, GameBancParamTypeId);
}
const u32& GameBancParam::GetBakeVariant() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::bakeVariant, &GameBancParam::ownBakeVariant,
                                       GameBancParamTypeId);
}
const u32& GameBancParam::GetColourVariant() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::colourVariant, &GameBancParam::ownColourVariant,
                                       GameBancParamTypeId);
}
const u8& GameBancParam::GetUnk34d() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::unk34d, &GameBancParam::ownUnk34d, GameBancParamTypeId);
}
const u8& GameBancParam::GetUnk34e() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::unk34e, &GameBancParam::ownUnk34e, GameBancParamTypeId);
}
const u8& GameBancParam::GetB00() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::b00, &GameBancParam::ownB00, GameBancParamTypeId);
}
const u8& GameBancParam::GetCausticsOverride() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::causticsOverride, &GameBancParam::ownCausticsOverride,
                                       GameBancParamTypeId);
}
const u32& GameBancParam::GetCausticsFrameCycle() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::causticsFrameCycle,
                                       &GameBancParam::ownCausticsFrameCycle, GameBancParamTypeId);
}
const nn::util::Float3& GameBancParam::GetCausticsDir() const {
    return agl::utl::GetInheritedValue(this, &GameBancParam::causticsDir, &GameBancParam::ownCausticsDir,
                                       GameBancParamTypeId);
}

#define GSYS_SHADOW_SETTING_GETTER(Type, Getter, field, own)                                                    \
    const Type& SceneShadowSetting::Getter() const {                                                            \
        return agl::utl::GetInheritedValue(this, &SceneShadowSetting::field, &SceneShadowSetting::own,          \
                                           SceneShadowParamTypeId);                                             \
    }

GSYS_SHADOW_SETTING_GETTER(u8, GetIsEnableScreenSpaceShadow, isEnableScreenSpaceShadow, ownIsEnableScreenSpaceShadow)
GSYS_SHADOW_SETTING_GETTER(u8, GetIsIncludeFarActorToShadow, isIncludeFarActorToShadow, ownIsIncludeFarActorToShadow)
GSYS_SHADOW_SETTING_GETTER(f32, GetCloudShadowFadeInStart, cloudShadowFadeInStart, ownCloudShadowFadeInStart)
GSYS_SHADOW_SETTING_GETTER(f32, GetCloudShadowFadeInRange, cloudShadowFadeInRange, ownCloudShadowFadeInRange)
GSYS_SHADOW_SETTING_GETTER(u8, GetIsEnableStaticDepthShadow, isEnableStaticDepthShadow, ownIsEnableStaticDepthShadow)
GSYS_SHADOW_SETTING_GETTER(u8, GetIsEnableStaticLocalDepthShadow, isEnableStaticLocalDepthShadow,
                           ownIsEnableStaticLocalDepthShadow)
GSYS_SHADOW_SETTING_GETTER(u8, GetIsEnableAutoCalcSdShadowAabb, isEnableAutoCalcSdShadowAabb,
                           ownIsEnableAutoCalcSdShadowAabb)
GSYS_SHADOW_SETTING_GETTER(RmUint3, GetManualStaticDepthShadowAabbMin, manualStaticDepthShadowAabbMin,
                           ownManualStaticDepthShadowAabbMin)
GSYS_SHADOW_SETTING_GETTER(RmUint3, GetManualStaticDepthShadowAabbMax, manualStaticDepthShadowAabbMax,
                           ownManualStaticDepthShadowAabbMax)
GSYS_SHADOW_SETTING_GETTER(u8, GetIsEnableFadeStaticDepthShadow, isEnableFadeStaticDepthShadow,
                           ownIsEnableFadeStaticDepthShadow)
GSYS_SHADOW_SETTING_GETTER(u8, GetIsOverwriteTerrainPolygonOffset, isOverwriteTerrainPolygonOffset,
                           ownIsOverwriteTerrainPolygonOffset)
GSYS_SHADOW_SETTING_GETTER(f32, GetTerrainPolygonOffsetOffset, terrainPolygonOffsetOffset,
                           ownTerrainPolygonOffsetOffset)
GSYS_SHADOW_SETTING_GETTER(f32, GetTerrainPolygonOffsetScale, terrainPolygonOffsetScale, ownTerrainPolygonOffsetScale)
GSYS_SHADOW_SETTING_GETTER(u8, GetIsOverwritePolygonOffset, isOverwritePolygonOffset, ownIsOverwritePolygonOffset)
GSYS_SHADOW_SETTING_GETTER(f32, GetPolygonOffsetOffset, polygonOffsetOffset, ownPolygonOffsetOffset)
GSYS_SHADOW_SETTING_GETTER(f32, GetPolygonOffsetScale, polygonOffsetScale, ownPolygonOffsetScale)
GSYS_SHADOW_SETTING_GETTER(u32, GetShadowSoftnessRatio, shadowSoftnessRatio, ownShadowSoftnessRatio)
GSYS_SHADOW_SETTING_GETTER(u8, GetIsDgnLocalDepthAoWithIntensity, isDgnLocalDepthAoWithIntensity,
                           ownIsDgnLocalDepthAoWithIntensity)
GSYS_SHADOW_SETTING_GETTER(u8, GetUseJitteringAndBlurAtLds, useJitteringAndBlurAtLds, ownUseJitteringAndBlurAtLds)

#undef GSYS_SHADOW_SETTING_GETTER

const RmUint3& ShadowBoxParam::GetValue14() const {
    return agl::utl::GetInheritedValue(this, &ShadowBoxParam::value14, &ShadowBoxParam::ownValue14,
                                       SceneShadowParamTypeId);
}
const f32& ShadowBoxParam::GetValue20() const {
    return agl::utl::GetInheritedValue(this, &ShadowBoxParam::value20, &ShadowBoxParam::ownValue20,
                                       SceneShadowParamTypeId);
}
const nn::util::Float3& ShadowBoxParam::GetTranslation() const {
    return agl::utl::GetInheritedValue(this, &ShadowBoxParam::translation, &ShadowBoxParam::ownTranslation,
                                       SceneShadowParamTypeId);
}
const nn::util::Float3& ShadowBoxParam::GetRotation() const {
    return agl::utl::GetInheritedValue(this, &ShadowBoxParam::rotation, &ShadowBoxParam::ownRotation,
                                       SceneShadowParamTypeId);
}
const nn::util::Float3& ShadowBoxParam::GetHalfExtent() const {
    return agl::utl::GetInheritedValue(this, &ShadowBoxParam::halfExtent, &ShadowBoxParam::ownHalfExtent,
                                       SceneShadowParamTypeId);
}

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
        const s32 type = fog.GetType();
        const nn::util::Float4& color = fog.GetColor();
        const f32 colorScale = ColorScale(color.w);
        const nn::util::Float4& mulColor = fog.GetMulColor();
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
        slot2.x = fog.GetMainLightAttenuationStrength();
        slot2.y = fog.GetAmbientLightAttenuationStrength();
    });
}

/// The fog record of each water type (an unknown type takes record 0): its colours with their densities 7 - 8a and
/// its scalars
void SetFogRecords(EnvFogRecord records[5], const ParamObjGroup<WaterFogParam>& waterFogs) {
    ForEachWaterFog(waterFogs, [&](const WaterFogParam& fog) {
        const u32 type = static_cast<u32>(fog.GetType());
        EnvFogRecord& record = records[type < 5 ? type : 0];
        record.mulColor = fog.GetMulColor();
        record.mulColorDensity = 7.0f - record.mulColor.w * 8.0f;
        record.color = fog.GetColor();
        record.colorDensity = 7.0f - record.color.w * 8.0f;
        record.mieAnisotropy = fog.GetMieAnisotropy();
        record.emissionColor = fog.GetEmissionColor();
        record.emissionDensity = 7.0f - record.emissionColor.w * 8.0f;
        record.nearDensity = fog.GetNearDensity();
        record.nearFadeStart = fog.GetNearFadeStart();
        record.nearFadeEnd = fog.GetNearFadeEnd();
        record.farDensity = fog.GetFarDensity();
        record.farFadeStart = fog.GetFarFadeStart();
        record.farFadeEnd = fog.GetFarFadeEnd();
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
u32 CopySky(RmScene* pScene, EnvView* pView, u32 viewIndex) {
    const RmSkyGround* pSource = pScene->pSkySource;
    if (!(pSource->flags & RmSkyGround::Flag_Copy)) return pSource->flags;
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

    pSky->unk6fc = 1.0f;
    pSky->sunColorScale = pSource->unk6fc;
    pSky->sunColor.x = pSource->sunColorScale * pSource->sunColor.x;
    pSky->sunColor.y = pSource->sunColorScale * pSource->sunColor.y;
    pSky->sunColor.z = pSource->sunColorScale * pSource->sunColor.z;
    for (s32 i = 0; i < 7; ++i) pSky->colorKeys[i].color = pSource->colorKeys[i].color;
    pSky->worldAltitude = pSource->worldAltitude;
    pSky->viewDirYOffset = pSource->viewDirYOffset;
    pSky->zenithAngleScale = pSource->zenithAngleScale;
    pSky->colorKeys[6].unk10 = pSource->colorKeys[6].unk10;
    pSky->fogStart = pSource->fogStart;
    pSky->fogEnd = pSource->fogEnd;
    pSky->unk8c0 = ClampNegativeToZero(pSource->unk8c0);
    pSky->unk8e0 = ClampNegativeToZero(pSource->unk8e0);
    pSky->unk900 = ClampNegativeToZero(pSource->unk900);
    pSky->unk9c0.x = pSource->unk9c0.x;
    pSky->unk9c0.y = pSource->unk9c0.y;
    pSky->unk9c0.z = pSource->unk9c0.z;
    pSky->unk920 = pSource->unk920;
    pSky->unk940 = pSource->unk940;
    pSky->unk960 = ClampNegativeToZero(pSource->unk960);
    pSky->unk9c0.w = pScene->exposureDb0 * pScene->unkDbc * pSource->unk9c0.w;
    pSky->unk980 = pSource->unk980 < 0.5f ? 0.5f : pSource->unk980;
    pSky->unk9a0 = ClampNegativeToZero(pSource->unk9a0);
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
void SetSkyFog(RmScene* pScene, EnvView* pView, RmItem* pItem, u32 viewIndex, u32 skyFlags) {
    const RmSkyGround* pSource = pScene->pSkySource;
    constexpr u32 FogFlags = RmSkyGround::Flag_Copy | RmSkyGround::Flag_Fog;
    if ((skyFlags & FogFlags) == FogFlags && pSource->pFogSettings->enabledA == 1 &&
        pSource->pFogSettings->enabledB == 1) {
        constexpr f32 Epsilon = 1.1920929e-6f;
        const f32 scale = 1.0f / (pSource->fogEnd - pSource->fogStart);
        pItem->skyFogScale = scale;
        pItem->skyFogOffset = scale * pSource->fogStart;
        pItem->unk608 = pScene->pSkySource->colorKeys[6].unk10;
        pItem->unk614 = ClampNegativeToZero(pSource->unk900);
        pItem->unk618 = ClampNegativeToZero(pSource->unk8c0);
        pItem->unk61c = pSource->pFogSettings->horizonCosine;
        pItem->unk60c = pScene->unkDe8;
        pItem->unk610 = nn::util::math::fmax(ClampNegativeToZero(pSource->unk8e0), Epsilon);
        const f32 scale2 = 1.0f / (pSource->unk940 - pSource->unk920);
        pItem->unk620 = scale2;
        pItem->unk624 = scale2 * pSource->unk920;
        pItem->unk62c = 1.0f;
        pItem->unk628 = (pScene->envFlags & EnvFlag::SkyFog628Off) == 0 ? 1.0f : 0.0f;
        pItem->unk638 = nn::util::math::fmax(pSource->unk980 < 0.5f ? 0.5f : pSource->unk980, Epsilon);
        pItem->unk630 = nn::util::math::fmax(ClampNegativeToZero(pSource->unk960), Epsilon);
        const f32 unk9a0 = ClampNegativeToZero(pSource->unk9a0);
        pItem->unk63c = 1.0f - (unk9a0 > kSkyFogMax ? kSkyFogMax : unk9a0);
        pItem->unk640 = pSource->unk9c0;
    } else {
        pItem->unk608 = 0.0f;
        pItem->unk60c = 0.0f;
        pItem->unk618 = 0.0f;
        pItem->unk61c = 0.0f;
        pItem->unk628 = 0.0f;
        pItem->unk62c = 0.0f;
        pItem->unk5f0 = {0.0f, 0.0f, 0.0f, 0.0f};
        pItem->skyFogScale = 5e-4f;
        pItem->skyFogOffset = 5e-5f;
        pItem->unk610 = 1.0f;
        pItem->unk614 = 1.0f;
        pItem->unk620 = 1.0f;
        pItem->unk624 = 0.0f;
        pItem->unk630 = 1.0f;
        pItem->unk634 = 0.0f;
        pItem->unk638 = 1.0f;
        pItem->unk63c = 0.0f;
        pItem->unk640 = {1.0f, 0.0f, 1.0f, 0.0f};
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
    const f32 unk3d4 = pScene->unk1544 == 1 ? pScene->unk1540 : param.GetMainCharaLightDampWidth();
    pItem->unk3d4 = unk3d4;
    pItem->unk3d8 = 1.0f / nn::util::math::pow(unk3d4, 4.0f);
    pItem->unk3dc = pScene->unkEf0;
    pItem->unk3e0 = pScene->unkD78;
    pItem->unk3e4 = pScene->unkD7c;
    if (pScene->envFlags & EnvFlag::OverrideD78) {
        pItem->unk3e0 = (pScene->envFlags & EnvFlag::D78On) == 0 ? 0.0f : 1.0f;
        pItem->unk3e4 = (pScene->envFlags & EnvFlag::D7cOn) == 0 ? 0.0f : 1.0f;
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
    pItem->unk18c = 0.0f;
    pItem->rainFallIntensity = param.GetRainFallIntensity() * rainScale;
}

/// The stage section: the light slots of the stage's water fogs, its unk346 flag (returned), the height map words at
/// the player's height, and the c10 object's mode bytes from the scene's stage mode
f32 UpdateStage(RmScene* pScene, RmItem* pItem) {
    f32 stageFlag = 0.0f;
    GameBancParamResource* pResource = AcquireStageResource(*s_pStageOwner);
    if (!pResource) return stageFlag;
    if (const GameBancParam* pStage = pResource->pParam) {
        SetLightSlots(pItem, pStage->GetWaterFogs());
        stageFlag = pStage->GetUnk346() != 0 ? 1.0f : 0.0f;
        const void* pHeightMapParam = pStage->GetHeightMapParam();
        u16 layer = 0;
        if (pScene->pFluid) nn::util::CopyMemory(&layer, pScene->pFluid->heightMapLayer, sizeof(layer));
        const f32 playerY = s_pEnvPlayer->position.y;
        CalcHeightMapParams(playerY, &pItem->heightMapParam0, &pItem->heightMapParam1, pHeightMapParam, layer);
        nn::util::Float4 fogParam0, fogParam1;
        CalcHeightMapParamsB(s_pEnvPlayer->position.y, &fogParam0, &fogParam1, pHeightMapParam);
        pScene->pVolumeFog->pContext->heightMapParam0 = fogParam0;
        pScene->pVolumeFog->pContext->heightMapParam1 = fogParam1;

        const u32 tableFlag = LookUpNamedFlag(*s_pNamedFlags, StageModeFlagKey);
        const StageMode& stageMode = pStage->GetMode();
        StageMode mode = pScene->stageMode;
        if (mode == StageMode::FromParam) {
            const u32 mode3 = tableFlag | static_cast<u8>(s_pEnvE898->flags >> EnvE898::StageMode3Bit);
            mode = (mode3 & 1) ? StageMode::Mode3 : stageMode;
        }
        EnvC10* pC10 = pScene->pC10;
        pC10->modeNot1 = mode != StageMode::Mode1;
        pC10->modeIs2 = mode == StageMode::Mode2;
        pC10->modeNot3 = mode != StageMode::Mode3;
        if ((pScene->envFlags & EnvFlag::C10FromEnv) == 0) {
            pC10->unk2c = static_cast<u8>((pScene->renderFlags >> EnvRenderFlag::C10Unk2cBit) & 1);
        } else {
            pC10->unk2c = static_cast<u8>((pScene->envFlags >> EnvFlag::C10ValueBit) & 1);
        }
    }
    ReleaseStageResource(pResource, s_pReleaseQueue);
    return stageFlag;
}

/// The water fog words move toward the env parameter's water fog by the blend weight; the last two toward 0
void BlendWaterFog(RmScene* pScene, RmItem* pItem) {
    const WaterFogParam& fog = *GetEnvParam(pScene).GetWaterFog();
    const nn::util::Float4& color = fog.GetColor();
    const f32 colorScale = ColorScale(color.w);
    const nn::util::Float4& mulColor = fog.GetMulColor();
    const f32 mulColorScale = ColorScale(mulColor.w);
    const f32 weight = pScene->blendWeight;
    nn::util::Float4& waterFogColor = pItem->waterFogColor;
    // (x: the colour's part less the current value first, as the engine orders it)
    const f32 deltaX = (1.0f - mulColor.x) * mulColorScale + (color.x * colorScale - waterFogColor.x);
    waterFogColor.x = deltaX * weight + waterFogColor.x;
    waterFogColor.y = Lerp(waterFogColor.y, (1.0f - mulColor.y) * mulColorScale + color.y * colorScale, weight);
    waterFogColor.z = Lerp(waterFogColor.z, (1.0f - mulColor.z) * mulColorScale + color.z * colorScale, weight);
    waterFogColor.w = waterFogColor.w - waterFogColor.w * weight;
    const f32 mainLight = fog.GetMainLightAttenuationStrength();
    const f32 ambientLight = fog.GetAmbientLightAttenuationStrength();
    pItem->unk178 = pItem->unk178 - pItem->unk178 * pScene->blendWeight;
    pItem->unk17c = pItem->unk17c - pItem->unk17c * pScene->blendWeight;
    pItem->waterFogMainLightAttenuation = Lerp(pItem->waterFogMainLightAttenuation, mainLight, pScene->blendWeight);
    pItem->waterFogAmbientLightAttenuation =
        Lerp(pItem->waterFogAmbientLightAttenuation, ambientLight, pScene->blendWeight);
}

/// Record 4 moves toward the env parameter's water fog: the colours by the weight clamped to [0, 1], the densities
/// in the 10^x domain, the scalars by the weight
void BlendFogRecord(RmScene* pScene, EnvFogRecord& record) {
    const WaterFogParam& fog = *GetEnvParam(pScene).GetWaterFog();
    const nn::util::Float4& mulColor = fog.GetMulColor();
    const nn::util::Float4& color = fog.GetColor();
    const f32 mieAnisotropy = fog.GetMieAnisotropy();
    const nn::util::Float4& emissionColor = fog.GetEmissionColor();
    const f32 nearDensity = fog.GetNearDensity();
    const f32 nearFadeStart = fog.GetNearFadeStart();
    const f32 nearFadeEnd = fog.GetNearFadeEnd();
    const f32 farDensity = fog.GetFarDensity();
    const f32 farFadeStart = fog.GetFarFadeStart();
    const f32 farFadeEnd = fog.GetFarFadeEnd();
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

/// The volume fog words, the scene's unk14f0, and the caustics: the env parameter's colour times the intensities, its
/// directions times the caustics clock over its cycles (the scene can override the direction and cycle)
void SetVolumeFogAndCaustics(RmScene* pScene, RmItem* pItem, f32 stageFlag) {
    const ModelSceneEnvParam& param = GetEnvParam(pScene);
    pItem->unk300 = pScene->pWaterVolumes->unk29c;
    pItem->unk3c = stageFlag;
    const EnvVolumeFog* pFog = pScene->pVolumeFog;
    pItem->volumeFogWords[0] = pFog->startDistance;
    pItem->volumeFogWords[1] = pFog->endDistance;
    pItem->volumeFogWords[2] = pFog->zPower;
    pItem->volumeFogWords[3] = pFog->resScale.z;
    pItem->volumeFogWords[4] = pFog->resScale.x;
    pItem->volumeFogWords[5] = pFog->resScale.y;
    pItem->volumeFogWords[6] = pFog->resScale.z;
    pItem->volumeFogWords[7] = 0.0f;

    f32 unk14f0;
    if (pScene->unk11a3 == 1) {
        unk14f0 = 0.0f;
    } else if (pScene->unk11a1 == 1 || (pScene->flags1178 & RmScene::Flag1178_Unk14f0)) {
        unk14f0 = 1.0f;
    } else {
        unk14f0 = 0.0f;
    }
    pScene->unk14f0 = unk14f0;
    pItem->unk250.x = unk14f0;
    pItem->unk250.y = pScene->unk11a0 != 0 && pScene->unk11a2 == 0 ? 1.0f : 0.0f;
    pItem->unk250.w = 0.0f;
    pItem->unk250.z = pScene->unk14f8;

    nn::util::Float3 causticsDir = param.GetCausticsDir();
    f32 frameCycle;
    const f32& paramFrameCycle = param.GetCausticsFrameCycle();
    if (pScene->causticsOverride == 1) {
        causticsDir = pScene->causticsDirOverride;
        frameCycle = static_cast<f32>(pScene->causticsFrameCycleOverride);
    } else {
        frameCycle = paramFrameCycle;
    }
    const nn::util::Float4& causticsColor = param.GetCausticsColor();
    pItem->causticsColor.x = causticsColor.x * pScene->causticsIntensity;
    pItem->causticsColor.y = causticsColor.y * pScene->causticsIntensity;
    pItem->causticsColor.z = causticsColor.z * pScene->causticsIntensity;
    pItem->causticsColor.w = pScene->unkDc4 < pScene->unkDc8 ? pScene->unkDc4 : pScene->unkDc8;
    pItem->causticsReflectionColor.x = causticsColor.x * pScene->causticsReflectionIntensity;
    pItem->causticsReflectionColor.y = causticsColor.y * pScene->causticsReflectionIntensity;
    pItem->causticsReflectionColor.z = causticsColor.z * pScene->causticsReflectionIntensity;
    pItem->causticsReflectionColor.w = causticsColor.w * pScene->causticsReflectionIntensity;
    const f32 phase = pScene->causticsClock / frameCycle;
    pItem->causticsDir.x = phase * causticsDir.x;
    pItem->causticsDir.y = phase * causticsDir.y;
    pItem->causticsDir.z = phase * causticsDir.z;
    pItem->causticsDir.w = param.GetCausticsUvScale();
    const f32 reflectionPhase = pScene->causticsClock / param.GetCausticsReflectionFrameCycle();
    const nn::util::Float3& reflectionDir = param.GetCausticsReflectionDir();
    pItem->causticsReflectionDir.x = reflectionDir.x * reflectionPhase;
    pItem->causticsReflectionDir.y = reflectionDir.y * reflectionPhase;
    pItem->causticsReflectionDir.z = reflectionDir.z * reflectionPhase;
    pItem->causticsReflectionDir.w = param.GetCausticsReflectionUvScale();
}

/// The wind, the time and the player: the wind clock advances by speed / 120 per frame step, wrapped at 10000
void SetPlayerAndWind(RmScene* pScene, const RmModelScene* pModelScene, RmItem* pItem, const EnvPlayer* pPlayer,
                      f32 playerHeight, f32 playerUnk2ac) {
    pItem->unk30 = pScene->unkDdc;
    pItem->unk34 = pScene->unkDe0;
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
        const f32 unk1d8 = pCf8->unk528 - param.GetSsaoDistDampWidth();
        pItem->unk1d8 = unk1d8 < 0.0f ? 0.0f : unk1d8;
        pItem->unk1dc = pCf8->unk528 < 0.01f ? 0.01f : pCf8->unk528;
    }
    pItem->unk218 = (pScene->renderFlags & EnvRenderFlag::Item218) == 0 ? 0.0f : 1.0f;
    pItem->unk21c = (pScene->renderFlags & EnvRenderFlag::Item21c) == 0 ? 0.0f : 1.0f;
    pItem->shadowOffsetViewz = pScene->unkE68 * param.GetShadowOffsetViewzScale();
    pItem->shadowOffsetSkinScale = param.GetShadowOffsetSkinScale();
    pItem->localShadowOffset.x = param.GetLocalShadowOffsetLightV();
    pItem->localShadowOffset.y = param.GetLocalShadowOffsetLight();
    pItem->localShadowOffset.z = param.GetLocalShadowOffsetPowNL();
    pItem->localShadowOffset.w = param.GetLocalShadowOffsetDepthNrmWeight();
    const f32* pMargins = ViewRecord(pModelScene->pD60Records, pModelScene->d60RecordCount, viewIndex).pMargins;
    pItem->unk220 = {pMargins[0], pMargins[1], pMargins[2]};

    const f32 endDist = param.GetStaticShadowEndDist();
    const f32& startDist = param.GetBakeShadowStartDist();
    f32 start, end;
    if (pScene->staticDepthShadowOn == 1 && (pScene->envFlags & EnvFlag::NoStaticShadow) == 0) {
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
    pItem->localShadow[3] = pLocal->unkBa8;
    pItem->localShadow[4] = pLocal->staticShadowEnd;
    pItem->localShadow[5] = pLocal->unkC24 + pLocal->staticShadowEnd;
    pItem->localShadow[0] = pLocal->unkB88 * (1.0f / 12288.0f);
    pItem->localShadow[1] = pLocal->unkB88 * (1.0f / 12288.0f);
    pItem->localShadow[2] = pLocal->unkBa4;
    if (!(pScene->lodFlags & EnvLodFlag::LocalShadowKeep) &&
        (pScene->lodFlags & (EnvLodFlag::LocalShadowA | EnvLodFlag::LocalShadowB))) {
        pItem->localShadow[4] = 0.0f;
        pItem->localShadow[5] = 0.001f;
    }
    pItem->unk80 = pScene->unkEbc;
    if (pScene->envFlags & EnvFlag::ClearUnk80) pItem->unk80 = {0.0f, 0.0f, 0.0f, 0.0f};
    pItem->hemisphereColors[0] = pScene->hemisphereColors[0];
    pItem->hemisphereColors[1] = pScene->hemisphereColors[1];
    pItem->cloudShadowFadeInStart = pScene->cloudShadowFadeInStart;
    pItem->cloudShadowFadeInRangeInverse = 1.0f / pScene->cloudShadowFadeInRange;
    pItem->isDungeon = pScene->isDungeon != 0 ? 1.0f : 0.0f;
    pItem->unk260 = pScene->unk1534;
    pItem->unk264 = s_pEnvPlayer->renderingMode == 0 ? 0.2f : 0.5f;
    pItem->lightColor = pScene->lightColor;
    pItem->unk38 = pScene->unkEd0;
    const nn::util::Float3& sunDirection = pScene->pSkySource->sunDirection;
    pItem->skySunDirection = {sunDirection.x, sunDirection.y, sunDirection.z, 0.0f};
    const nn::util::MatrixRowMajor4x3f& world = pView->pCameras[0].worldMatrix;
    pItem->cameraPosition = {world.m[0][3], world.m[1][3], world.m[2][3], 1.0f};

    RmShadowQuality* pSun = pScene->pQuality;
    const f32 fadeOutDist = param.GetDynamicDepthShadowFadeOutDist();
    const f32 fadeRange =
        nn::util::math::fmax(fadeOutDist + (pSun->depthShadowFadeOutEnd - pSun->depthShadowFadeOutStart), 1.0f);
    pItem->depthShadowFadeScale = 1.0f / fadeRange;
    pItem->depthShadowFadeOffset = (pSun->depthShadowFadeOutEnd - fadeRange) * (1.0f / fadeRange);
    pItem->unk498 = pItem->unk640.z;
    pItem->unk49c = pItem->unk640.w;
    for (s32 i = 0; i < 8; ++i) pItem->unk430[i] = 0.0f;
    pItem->lastCubeIndex = static_cast<f32>(pModelScene->pCubeCull->count - 1);
    pItem->skyFogCopy[0] = pItem->skyFogScale;
    pItem->skyFogCopy[1] = pItem->skyFogOffset;
    pItem->skyFogCopy[2] = pItem->unk608;
    pItem->skyFogCopy[3] = pItem->unk60c;
    pItem->skyFogCopy[4] = pItem->unk620;
    pItem->skyFogCopy[5] = pItem->unk624;
    pItem->skyFogCopy[6] = pItem->unk628;
    pItem->skyFogCopy[7] = pItem->unk62c;
    pItem->skyFogCopy[8] = pItem->unk610;
    pItem->skyFogCopy[9] = pItem->unk614;
    pItem->skyFogCopy[10] = pItem->unk618;
    pItem->skyFogCopy[11] = pItem->unk61c;
    pItem->skyFogCopy[12] = pItem->unk630;
    pItem->skyFogCopy[13] = pItem->unk634;
    pItem->skyFogCopy[14] = pItem->unk638;
    pItem->skyFogCopy[15] = pItem->unk63c;
    pItem->skyFogCopy[16] = pItem->unk640.x;
    pItem->skyFogCopy[17] = pItem->unk640.y;
    pItem->shadowOffset.x = param.GetShadowOffsetLightV();
    pItem->shadowOffset.y = param.GetShadowOffsetLight();
    pItem->shadowOffset.z = param.GetShadowOffsetPowNL();
    pItem->shadowOffset.w = param.GetShadowOffsetDepthNrmWeight();
    const EnvVolumeFog* pFog = pScene->pVolumeFog;
    if (pFog->clearUnk49c == 1) pItem->unk49c = 0.0f;
    if (pFog->clearSkyFogCopy10 == 1) pItem->skyFogCopy[10] = 0.0f;
    if (EnvB28* pB28 = pModelScene->pB28) pB28->unk2b0 = pFog->unk1276 ^ 1;

    // the sun's view record
    pSun->lightDirection = pScene->lights.pMain->direction;
    EnvSunViewRecord& sunView = ViewRecord(pSun->pViews, pSun->viewCount, viewIndex);
    sunView.unk00 = ViewRecord(pScene->pB78->pViews, pScene->pB78->viewCount, viewIndex).focus;
    sunView.unk08 = 1.0f;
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
    if (!(pScene->renderFlags & EnvRenderFlag::SkipD60Update)) {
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
    pScene->cameraReserved268[0] = viewCamera.flags;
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

    const u32 skyFlags = CopySky(pScene, pView, viewIndex);
    RmItem* pItem = &ViewRecord(pScene->pItems, pScene->itemCount, viewIndex);
    SetSkyFog(pScene, pView, pItem, viewIndex, skyFlags);

    const EnvPlayer* pPlayer = s_pEnvPlayer;
    const f32 playerHeight = pPlayer->height;
    const f32 playerUnk2ac = pPlayer->unk2ac;
    SetScalarInputs(pScene, pItem);

    SetLightSlots(pItem, GetEnvParam(pScene).GetWaterFogs());
    const f32 stageFlag = UpdateStage(pScene, pItem);

    BlendWaterFog(pScene, pItem);
    EnvFogRecord records[5];
    for (EnvFogRecord& record : records) record.SetDefaults();
    SetFogRecords(records, GetEnvParam(pScene).GetWaterFogs());
    if (GameBancParamResource* pResource = AcquireStageResource(*s_pStageOwner)) {
        if (const GameBancParam* pStage = pResource->pParam) SetFogRecords(records, pStage->GetWaterFogs());
        ReleaseStageResource(pResource, s_pReleaseQueue);
    }
    BlendFogRecord(pScene, records[4]);
    for (s32 i = 0; i < 5; ++i) pScene->pVolumeFog->fogSets[i] = records[i];

    SetVolumeFogAndCaustics(pScene, pItem, stageFlag);
    SetPlayerAndWind(pScene, pModelScene, pItem, pPlayer, playerHeight, playerUnk2ac);
    UpdateShadowsAndView(pScene, pModelScene, pView, pItem, viewIndex);
}

/// The "Dm_SY_Ocarina" event: while it runs and the game state says so, the c10 object's event words are set (else
/// cleared, unless it keeps them); the fluid's flag follows the event's name
void CheckOcarinaEvent(RmScene* pScene, const RmModelScene* pModelScene) {
    EnvC10* pC10 = pScene->pC10;
    u32 eventFlag = 0;
    bool keep = (pC10->flags & EnvC10::Flag_KeepOcarinaEvent) != 0;
    if (s_pEnvEvent) {
        bool match = false;
        if (const EnvNameString* pName = s_pEnvEvent->pName) {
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
        if (match) eventFlag = EnvFluid::Flag_OcarinaEvent;
    } else if (!keep) {
        pC10->ocarinaEvent = 0;
    }
    EnvFluid* pFluid = pScene->pFluid;
    pFluid->flags = (pFluid->flags & ~EnvFluid::Flag_OcarinaEvent) | eventFlag;
}

/// Phase 1: the procedural lights, the view record's light set from the light state, the record's split distances
/// (the cascade's split numerator over the caster's divisor, clamped, subtracted from the shadow parameters' values),
/// the scene's LOD distance limit, the view's setup, the Ocarina event
void UpdateLightsAndShadows(RmScene* pScene, RmModelScene* pModelScene, EnvView* pView, u32 viewIndex) {
    RmItem& item = ViewRecord(pScene->pItems, pScene->itemCount, viewIndex);
    UpdateProceduralLights(pScene, pScene->lights, item, viewIndex, s_pRmGraphicsState);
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
    const f32 margin = pScene->unkD9c * level;
    const f32 offset = level * (nn::util::math::fmin(scale, 1.0f) * pScene->unkD98);
    const RmShadowParams* pParams = pModelScene->pShadowParams;
    record.splitDistances[1] = pParams->splits[1].distance - margin;
    record.splitDistances[0] = pParams->splits[0].distance - offset;
    record.splitDistances[3] = pParams->splits[3].distance - margin;
    record.splitDistances[2] = pParams->splits[2].distance - offset;
    record.splitDistances[5] = pParams->splits[5].distance;
    record.splitDistances[4] = pParams->splits[4].distance;

    const f32 staticOffset = agl::utl::GetInheritedValue(pScene->pLodParamResource->pParam, &LodParam::staticOffset,
                                                         &LodParam::ownStaticOffset, EnvParamTypeId);
    pScene->lodDistanceLimit = -(staticOffset + pScene->lodDistanceOffset) - pScene->lodFovy * splitLevel;
    if (pModelScene->viewSetupFlags & 3) {
        pView->unk4e8 = 6.0f;
        pView->unk4ec = 7.0f;
        pView->setupFlags = (pView->setupFlags & ~EnvView::SetupFlag_ClearedByPhase1) | EnvView::SetupFlag_SetByPhase1;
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
    u8 flags = pModelScene->flags2ee2;
    if (unk0 && (pScene->renderFlags & EnvRenderFlag::FrameFlagUnk0)) {
        flags |= EnvFrameFlag::Unk0;
    } else {
        flags &= ~EnvFrameFlag::Unk0;
    }
    if (unk1 || (pScene->unk15f1 & 1) || (pScene->unk15f2 & 1)) {
        flags |= EnvFrameFlag::Unk1;
    } else {
        flags &= ~EnvFrameFlag::Unk1;
    }
    pModelScene->flags2ee2 = flags;

    EnvFrameViewRecordList* pList = pModelScene->pFrameViewRecords;
    EnvFrameViewRecord& record = ViewRecord(pList->pRecords, pList->recordCount, viewIndex);
    record.flags = (record.flags & ~EnvFrameViewRecord::Flag_ClearedByPhase2) | EnvFrameViewRecord::Flag_SetByPhase2;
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
