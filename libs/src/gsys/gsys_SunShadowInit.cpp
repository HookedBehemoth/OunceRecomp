// The shadow module's set-up (once, at the scene's build)
#include <cstdio>
#include <new>

#include "gsys/gsys_ScreenSpaceOcclusion.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {

/// The matrix types the module knows; any other is type 0
ShadowMatrixCalcType ToMatrixCalcType(s32 type) {
    const auto calcType = static_cast<ShadowMatrixCalcType>(type);
    const bool known = calcType == ShadowMatrixCalcType::Type1 || calcType == ShadowMatrixCalcType::Type2;
    return known ? calcType : ShadowMatrixCalcType::Type0;
}

}  // namespace

void SunShadowModule::Init(u32 viewCount, const EnvObjectSet* pEnvObjectSet, const ProjectionShadowTextures* pTextures,
                           const ShadowInitArg& arg) {
    pEnvObjects = pEnvObjectSet;
    pProjectionTextures = pTextures;
    InitPassSlots(arg.pHeap);

    if (pParam->createDepthShadow == 1) {
        InitDepthShadow(viewCount, arg.pHeap);
        paramRoot.addObj(&depthShadowParams, "depth_shadow_parameter_0");
        for (s32 view = 0; view < static_cast<s32>(viewCount); ++view) {
            viewEnable |= 1u << (view & 31);
            SunShadow& shadow = pShadows[static_cast<u32>(view) < shadowCount ? view : 0];
            shadow.boundingCalcType =
                pParam->checkOnly != 0 ? ShadowBoundingCalcType::PlanesOnly : ShadowBoundingCalcType::Type1;
        }
        if (pParam->exClipPlaneNum != 0) InitClipPlanes(pParam->exClipPlaneNum, arg.pHeap);
    }

    if (pParam->createStaticDepthShadow == 1) {
        paramRoot.addObj(&staticShadowParams, "static_depth_shadow_parameter");
        staticShadowLightName.init(sead::FixedSafeString<0x20>(), "light_name", "light_name", &staticShadowParams);
        StaticDepthShadowArg shadowArg;
        shadowArg.width = pParam->staticSdwWidth;
        shadowArg.mipLevelNum = pParam->staticSdwMipLevelNum;
        shadowArg.depthFormat = pParam->staticSdwDepthFormat;
        shadowArg.shadowMapFormat = pParam->staticSdwShadowMapFormat;
        shadowArg.matrixCalcType = ToMatrixCalcType(pParam->staticSdwShadowMapType);
        InitStaticDepthShadow(shadowArg, arg.pHeap);
        flags = flags | SunShadowModuleFlag::StaticDepthShadow;
        esmExponent = pParam->staticSdwEsmCoeff;
        staticShadowBias = pParam->staticSdwBias;
    }

    InitProjectionShadows(arg.pHeap);

    if ((pParam->createSsOcclusion & 1u) != 0) {
        pSsOcclusion = new (arg.pHeap, 8) ScreenSpaceOcclusion();
        pSsOcclusion->Init(viewCount, arg.pHeap);
        pSsOcclusion->removeObj(&pSsOcclusion->params);
        paramRoot.addObj(&pSsOcclusion->params, "ssao_parameter");
    }

    if (pParam->createMaskedLight == 1 && pParam->createLightPrePass == 1) InitShadowEntries(viewCount, arg.pHeap);

    if (pParam->createShadowMask == 1) {
        pShadowMask = new (arg.pHeap, 8) ShadowMask();
        pShadowMask->Init(viewCount, ShadowMask::InitSize, arg.pHeap);
    }

    if (pParam->createShadowPrePass == 1) {
        auto* pPrePass = new (arg.pHeap, 8) ShadowPrePassParams();
        pLightReceiver = pPrePass;
        pPrePass->Init(viewCount, arg.pHeap);
    }

    FinishInit();
}

void SunShadowModule::InitProjectionShadows(sead::Heap* pHeap) {
    const s32 num = pParam->projectionShadowNum;
    if (num >= 1) {
        // (the array alone: no count before it, as an array with a destructor has in this compiler)
        auto* pNew = static_cast<ProjectionShadow*>(
            operator new[](sizeof(ProjectionShadow) * static_cast<u32>(num), pHeap, 8, std::nothrow));
        if (pNew != nullptr) {
            for (s32 i = 0; i < num; ++i) ::new (static_cast<void*>(&pNew[i])) ProjectionShadow();
            projectionShadowCount = num;
            pProjectionShadows = pNew;
        }
    }

    for (s32 i = 0; i < projectionShadowCount; ++i) {
        ProjectionShadow& shadow = pProjectionShadows[i];
        char name[0x20];
        std::snprintf(name, sizeof(name), "projection_shadow_%d", i);
        shadow.removeObj(&shadow.params);
        paramRoot.addObj(&shadow.params, name);
        shadow.projName.init(sead::FixedSafeString<0x20>(), "proj_name", "proj_name", &shadow.params);
        shadow.density.init(1.0f, "density", "濃さ", &shadow.params);
        shadow.densityDrc.init(1.0f, "density_drc", "濃さ（DRC）", &shadow.params);
        shadow.useDensityDrc.init(0, "use_density_drc", "濃さとTVとDRCでわける", &shadow.params);
    }
}

void SunShadowModule::InitShadowEntries(u32 viewCount, sead::Heap* pHeap) {
    ShadowEntry* pNew = new (pHeap, 8, std::nothrow) ShadowEntry[ShadowEntry::InitCount];
    if (pNew != nullptr) {
        shadowEntryCount = ShadowEntry::InitCount;
        pShadowEntries = pNew;
    }
    for (u32 i = 0; i < shadowEntryCount; ++i) pShadowEntries[i].Init(viewCount, *this, pHeap);
}

void SunShadowModule::InitDepthShadow(u32 viewCount, sead::Heap* pHeap) {
    const bool cascaded = pParam->cascadeNum >= 2;
    const s32 cascadeNum = cascaded ? 4 : 1;
    pLightSource = nullptr;
    lightName.init(sead::FixedSafeString<0x20>(), "light_name", "light_name", &depthShadowParams);
    lightType.init(sead::FixedSafeString<0x20>(), "light_type", "light_type", &depthShadowParams);
    AllocateSunShadows(viewCount, pHeap);
    AllocateCascadeCameras(viewCount, static_cast<u32>(cascadeNum), pHeap);
    AllocateCascadeProjections(viewCount, static_cast<u32>(cascadeNum), pHeap);

    for (s32 k = 0; k < 4; ++k) {
        cascadeLimits[k].skipLimit = pParam->cascades[k].skipLimit;
        cascadeLimits[k].matrixCalcType = ToMatrixCalcType(pParam->cascades[k].matrixCalcType);
    }

    for (u32 i = 0; i < shadowCount; ++i) {
        SunShadow& shadow = pShadows[i];
        shadow.AllocateCascades(cascadeNum, pHeap);
        shadow.target.finishMode = 0;
        shadow.pCascadeCallback = &shadow.cascadeCallback;
        shadow.cascadeCallback.pVtable = ShadowCascadeCallback::GetClass();
        shadow.cascadeCallback.pModule = this;
        shadow.cascadeCallback.function = ShadowCascadeCallback::GetCascadeJobCall();
        shadow.target.viewDescriptorSync = pParam->forceArray;
        shadow.target.keyVariant = 1;

        const s32 limit = static_cast<s32>(shadow.recordCount);
        const s32 count = pParam->cascadeNum < limit ? pParam->cascadeNum : limit;
        shadow.cascadeCount = count > 1 ? count : 1;
        for (s32 k = 0; k < cascadeNum; ++k) {
            shadow.GetRecord(k).matrixCalcType = cascadeLimits[k].matrixCalcType;
            shadow.pCascadeNear[k] = pParam->cascadeNear[k].value;
            shadow.pMargins[k] = pParam->nearFarMargin;
        }
        shadow.pCascadeNear[shadow.cascadeCount] = pParam->cascadeFar;
    }
}

}  // namespace gsys
