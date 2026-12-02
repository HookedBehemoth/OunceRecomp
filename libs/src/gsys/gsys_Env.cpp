#include "gsys/gsys_Env.h"

#include <algorithm>
#include <cmath>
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

RmModelScene* GetMainScene(const RenderingModeGlobals& globals) {
    return *globals.pRoot->ppMainScene;
}

void SetBf0Mode(RmBf0* pObj, bool enable) {
    if (enable) {
        pObj->pInner->unkB = 1;
        pObj->flags &= ~0x40u;
    } else {
        pObj->pInner->unkB = 7;
        pObj->flags |= 0x40u;
    }
}

void SetBf0Level(RmBf0* pObj, u32 level) {
    static constexpr f32 kLevelValues[3] = {0.2f, 0.4f, 0.0f};
    const u8 oldLevel = pObj->level;
    pObj->level = static_cast<u8>(level);
    if (level <= 2) pObj->unk1c = kLevelValues[level];
    if (level != 2 && oldLevel == 2) pObj->unk18 = pObj->unk1c;
}

void SetCubeCullFar(RmScene* pScene, const RenderingModeGlobals& globals) {
    RmCubeCull* pCull = GetMainScene(globals)->pCubeCull;
    if (!pCull) return;
    const f32 farDistance = globals.pGraphics->renderingMode == RenderingMode::MainField ? 45.0f : 100.0f;
    pCull->farDistance = farDistance;
    RmCubeFar* pCubeFar = pScene->pCubeFar;
    const f32 nearFade = std::max(farDistance - GetCubeFarFadeRange(pCubeFar->pParamOwner->pNode), 0.0f);
    pCubeFar->nearFade = nearFade;
    pCubeFar->farFade = std::max(farDistance, nearFade + 0.01f);
}

void SetParamLocked(RmScene* pScene, RmParamSet* pSet, const char* pName, f32 value) {
    pScene->paramMutex.Lock();
    const s32 index = pSet->FindParam(pScene->paramContext, pName);
    if (index != -1) pSet->SetParam(pScene->paramContext, index, value);
    pScene->paramMutex.Unlock();
}

void SetDepthShadowParams(RmScene* pScene, f32 on, f32 scale, const RenderingModeGlobals& globals) {
    RmModelScene* pMain = GetMainScene(globals);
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

void ClearWordList(RmWordList& list) {
    list.unk18 = 0;
    list.unk10 = 0;
    for (s32 i = 0; i < list.count; ++i) list.pWords[i] = 0;
    list.unk14 = 0;
}

void ResetC00(RmC00* pC00) {
    ClearWordList(pC00->list318);
    ClearWordList(pC00->list338);
    ClearWordList(pC00->list358);
    pC00->flags3a4 |= 1u;
}

void SetLocalShadowFlag(RmLocalShadow* pLocal, u32 flag, u8 value) {
    if (value & 1u) {
        pLocal->flags |= flag;
    } else {
        pLocal->flags &= ~flag;
    }
}

// ---- Cascade pass key helpers -----------------------------------------------

constexpr u64 kQueue1Indices = 0x1f6c27d00ull;
constexpr u64 kQueue5Indices = 0x60ull;
constexpr s32 kQueue2Index = 0x10;
constexpr s32 kQueue3Index = 0x12;
constexpr s32 kQueue4Below = 5;
constexpr u32 kSunShadowPassByte = 8u;
constexpr u32 kCascadeViewBase = 5u;
constexpr u32 kCascadePassKindBase = 9u;
constexpr u32 kItemMaskSecondary = 0x20u;
constexpr u32 kItemMaskAll = 0xfu;
constexpr u32 kNoUnk0c = 0xffffu;
constexpr u8 kUnkB8Set = 0x5au;
constexpr u8 kUnkB8Clear = 0x5cu;
constexpr f32 kTenth = 0.1f;

inline s32 MaxZero(s32 w) { return static_cast<s32>(static_cast<u32>(w) & ~static_cast<u32>(w >> 31)); }
inline s32 MinZero(s32 w) { return static_cast<s32>(static_cast<u32>(w) & static_cast<u32>(w >> 31)); }
inline u32 SafeDivU32(u32 a, u32 b) { return b == 0 ? 0u : (a / b); }
inline s32 SafeDivS32(s32 a, s32 b) {
    if (b == 0) return 0;
    if (a == static_cast<s32>(0x80000000u) && b == -1) return static_cast<s32>(0x80000000u);
    return a / b;
}
inline u32 FloatToU32Sat(f32 v) {
    if (std::isnan(v) || v <= -1.0f) return 0u;
    if (v >= 4294967296.0f) return 0xffffffffu;
    return v < 0.0f ? 0u : static_cast<u32>(v);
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
        const bool horizontal = nn::util::Sqrt(d[0] * d[0] + d[2] * d[2]) > std::fabs(d[1]);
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

// ---- Parameter walk ---------------------------------------------------------

const ParamNode* GetParamParent(const ParamNode* pNode) {
    if (!pNode || pNode->hasParent == 0) return nullptr;
    const ParamLink* pLink = pNode->pParentLink;
    if (!pLink) return nullptr;
    if (pLink->generation != pNode->parentGeneration) return nullptr;
    return pLink->pParent;
}

const ParamNode* WalkParamNode(const ParamNode* pNode, u32 ownOffset) {
    for (;;) {
        if (pNode->bytes[ownOffset] & 1u) return pNode;
        const ParamNode* pParent = GetParamParent(pNode);
        if (!pParent) return pNode;
        pNode = pParent;
    }
}

// ---- Engine functions (the game's; these defaults stand in where none is bound) ----

__attribute__((weak)) s32 RmParamSet::FindParam(s32, const char*) const {
    return -1;
}

__attribute__((weak)) void RmParamSet::SetParam(s32, s32, f32) {}

__attribute__((weak)) s32 RmModelScene::GetViewCount() const {
    return static_cast<s32>(viewRecordCount);
}

__attribute__((weak)) void RmMutex::Lock() {}

__attribute__((weak)) void RmMutex::Unlock() {}

__attribute__((weak)) const f32& GetCubeFarFadeRange(const void*) {
    return DefaultParam<f32>();
}

__attribute__((weak)) void RmShadowBoxList::Reset() {}

__attribute__((weak)) RmShadowBox* RmShadowBoxList::AllocBox() {
    return nullptr;
}

__attribute__((weak)) const GameBancParamResource* AcquireGameBancParam(const void*) {
    return nullptr;
}

__attribute__((weak)) void ReleaseGameBancParam(const GameBancParamResource*) {}

__attribute__((weak)) const GameBancParam* GameBancParam::GetParent() const {
    return nullptr;
}

__attribute__((weak)) const ShadowBoxParamGroup* GameBancParam::GetShadowBoxGroups() const {
    return nullptr;
}

__attribute__((weak)) const u32& GameBancParam::GetUnkE8() const { return DefaultParam<u32>(); }
__attribute__((weak)) const u8& GameBancParam::GetUnk15f1() const { return DefaultParam<u8>(); }
__attribute__((weak)) const u8& GameBancParam::GetB00() const { return DefaultParam<u8>(); }
__attribute__((weak)) const u8& GameBancParam::GetCausticsOverride() const { return DefaultParam<u8>(); }
__attribute__((weak)) const u32& GameBancParam::GetCausticsFrameCycle() const { return DefaultParam<u32>(); }
__attribute__((weak)) const RmUint3& GameBancParam::GetCausticsDir() const { return DefaultParam<RmUint3>(); }

__attribute__((weak)) const u8& SceneShadowSetting::GetSsEnable() const { return DefaultParam<u8>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetQuality8a() const { return DefaultParam<u8>(); }
__attribute__((weak)) const f32& SceneShadowSetting::GetCloudShadowFadeInStart() const { return DefaultParam<f32>(); }
__attribute__((weak)) const f32& SceneShadowSetting::GetCloudShadowFadeInRange() const { return DefaultParam<f32>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetLodBit0() const { return DefaultParam<u8>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetLodBit2() const { return DefaultParam<u8>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetUnk11d4() const { return DefaultParam<u8>(); }
__attribute__((weak)) const RmUint3& SceneShadowSetting::GetUnk11bc() const { return DefaultParam<RmUint3>(); }
__attribute__((weak)) const RmUint3& SceneShadowSetting::GetUnk11c8() const { return DefaultParam<RmUint3>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetIsEnableStaticDepthShadow() const { return DefaultParam<u8>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetLocalBit20() const { return DefaultParam<u8>(); }
__attribute__((weak)) const f32& SceneShadowSetting::GetLocalBb8() const { return DefaultParam<f32>(); }
__attribute__((weak)) const f32& SceneShadowSetting::GetLocalBb4() const { return DefaultParam<f32>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetLocalBit21() const { return DefaultParam<u8>(); }
__attribute__((weak)) const f32& SceneShadowSetting::GetLocalBb0() const { return DefaultParam<f32>(); }
__attribute__((weak)) const f32& SceneShadowSetting::GetLocalBac() const { return DefaultParam<f32>(); }
__attribute__((weak)) const u32& SceneShadowSetting::GetLocalC2c() const { return DefaultParam<u32>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetLocalBit19() const { return DefaultParam<u8>(); }
__attribute__((weak)) const u8& SceneShadowSetting::GetLocalBit14() const { return DefaultParam<u8>(); }

__attribute__((weak)) const RmUint3& ShadowBoxParam::GetValue14() const { return DefaultParam<RmUint3>(); }
__attribute__((weak)) const f32& ShadowBoxParam::GetValue20() const { return DefaultParam<f32>(); }
__attribute__((weak)) const nn::util::Float3& ShadowBoxParam::GetTranslation() const {
    return DefaultParam<nn::util::Float3>();
}
__attribute__((weak)) const nn::util::Float3& ShadowBoxParam::GetRotation() const {
    return DefaultParam<nn::util::Float3>();
}
__attribute__((weak)) const nn::util::Float3& ShadowBoxParam::GetHalfExtent() const {
    return DefaultParam<nn::util::Float3>();
}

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

void SetExposureEnv(RmScene* pScene, f32 ev, f32 exposureDac, f32 exposureDb0, const RenderingModeGlobals& globals) {
    RmModelScene* pMain = GetMainScene(globals);
    if (pMain) {
        pScene->ev = ev;
        pScene->exposureDac = exposureDac;
        pScene->exposureDb0 = (pScene->renderFlags & RmScene::RenderFlag_UseExposureScale) ? exposureDac : exposureDb0;
        RmC00* pC00 = pScene->pC00;
        pC00->ev2fc = ev;
        if (!(pC00->flags3a0 & 4u)) pC00->ev378 = ev;
    }
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_exposure", std::min(ev / 18.0f + 1.0f / 9.0f, 1.0f));
    const s32 viewCount = pMain->GetViewCount();
    for (s32 i = 0; i < viewCount; ++i) {
        RmItem& item = pScene->pItems[static_cast<u32>(i) < pScene->itemCount ? i : 0];
        item.exposure[0] = pScene->exposureDb0;
        item.exposure[1] = pScene->exposureDac;
        item.exposure[2] = pScene->exposureDb0 / pScene->exposureDac;
        item.exposure[3] = pScene->ev;
    }
}

void ApplySceneBancShadowSetting(RmScene* pScene, const RenderingModeGlobals& globals) {
    const GameBancParamResource* pResource = AcquireGameBancParam(globals.pStageOwner->bancParamSlot);
    pScene->pShadowBoxes->Reset();
    pScene->unk15f1 = 0;
    const GameBancParam* pStage = pResource ? pResource->pParam : nullptr;
    if (pStage) {
        // The SceneShadowSetting: the first object of the $parent chain that holds one, else the last.
        const GameBancParam* pHolder = pStage;
        while (!(pHolder->sceneShadowSettingOwn & 1u)) {
            const GameBancParam* pParent = pHolder->GetParent();
            if (!pParent) break;
            pHolder = pParent;
        }
        const SceneShadowSetting& setting = *pHolder->pSceneShadowSetting;

        pScene->pC08->flags = static_cast<u8>((pScene->pC08->flags & ~1u) | setting.GetSsEnable());
        pScene->pQuality->unk8a = setting.GetQuality8a();
        pScene->cloudShadowFadeInStart = setting.GetCloudShadowFadeInStart();
        pScene->cloudShadowFadeInRange = setting.GetCloudShadowFadeInRange();
        if (setting.GetLodBit0() == 1) {
            pScene->lodFlags |= 1u;
        } else {
            pScene->lodFlags &= ~1u;
        }
        if (setting.GetLodBit2() == 1) {
            pScene->lodFlags |= 4u;
        } else {
            pScene->lodFlags &= ~4u;
        }
        pScene->unk11d4 = setting.GetUnk11d4();
        pScene->unk11bc = setting.GetUnk11bc();
        pScene->unk11c8 = setting.GetUnk11c8();
        pScene->staticDepthShadowOn = setting.GetIsEnableStaticDepthShadow();
        RmLocalShadow* pLocal = pScene->pLocalShadow;
        SetLocalShadowFlag(pLocal, RmLocalShadow::Flag_Bit20, setting.GetLocalBit20());
        pLocal->unkBb8 = setting.GetLocalBb8();
        pLocal->unkBb4 = setting.GetLocalBb4();
        SetLocalShadowFlag(pLocal, RmLocalShadow::Flag_Bit21, setting.GetLocalBit21());
        pLocal->unkBb0 = setting.GetLocalBb0();
        pLocal->unkBac = setting.GetLocalBac();
        pLocal->unkC2c = setting.GetLocalC2c();
        SetLocalShadowFlag(pLocal, RmLocalShadow::Flag_Bit19, setting.GetLocalBit19());
        SetLocalShadowFlag(pLocal, RmLocalShadow::Flag_Bit14, setting.GetLocalBit14());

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
                box.unk68 = 0;
                box.unk6c = -1.0f;
                if (RmShadowBox* pRecord = pScene->pShadowBoxes->AllocBox()) *pRecord = box;
                ++i;
            } while (i < pGroup->count);
        }

        pScene->pShadowBoxes->unkE8 = pStage->GetUnkE8();
        pScene->unk15f1 = pStage->GetUnk15f1();
        pScene->pB00->value = pStage->GetB00();
        pScene->causticsOverride = pStage->GetCausticsOverride();
        pScene->causticsFrameCycleOverride = pStage->GetCausticsFrameCycle();
        pScene->causticsDirOverride = pStage->GetCausticsDir();
    }
    ReleaseGameBancParam(pResource);
}

void ApplySceneRenderingMode(RmScene* pScene, const RenderingModeGlobals& globals) {
    if (!(pScene->renderFlags & RmScene::RenderFlag_ApplyRenderingMode)) return;
    const RenderingMode mode = globals.pGraphics->renderingMode;
    RmModelScene* pMain = GetMainScene(globals);

    if (RmGate968* pGate = pScene->pGate968) {
        pGate->value = 0xff;
        if (RmL2ed8* pObj = pMain->pObj2ed8) pObj->flags |= 2u;
        if (mode == RenderingMode::Unnamed3) pGate->value = 0;
    }
    const f32 unkDb4 = mode == RenderingMode::MainField ? 1.0f : 0.0f;
    pScene->unkDb4 = unkDb4;
    if (RmModelScene* pScene2 = GetMainScene(globals)) {
        pScene2->pObj19c0->unk5c4 = unkDb4;
        pScene2->pObj19c0->unk5c8 = unkDb4;
    }

    if (mode == RenderingMode::Dungeon || mode == RenderingMode::Unnamed6) {
        ResetSunShadowQuality(pScene->pQuality, ShadowQualityClass::Class1);
        pScene->pC00->unk398 = 1;
        pMain->pShadowParams->cascadesOn = 0;
    } else if (mode == RenderingMode::Unnamed5) {
        ResetSunShadowQuality(pScene->pQuality, ShadowQualityClass::Class2);
        pScene->pC00->unk398 = 0;
        pMain->pShadowParams->cascadesOn = 1;
    } else if (mode == RenderingMode::Unnamed4) {
        ResetSunShadowQuality(pScene->pQuality, ShadowQualityClass::Class2);
        pScene->pC00->unk398 = 0;
        pMain->pShadowParams->cascadesOn = 0;
    } else {
        ResetSunShadowQuality(pScene->pQuality, ShadowQualityClass::Class0);
        pScene->pC00->unk398 = 0;
        pMain->pShadowParams->cascadesOn = 1;
    }
    pScene->unkDc8 = mode == RenderingMode::Dungeon ? 0.0f : 1.0f;
    pScene->pC60->flags |= 1u;
    pScene->unk1555 = mode == RenderingMode::Dungeon ? 1 : 0;

    if (mode == RenderingMode::Viewer || mode == RenderingMode::Unnamed4 || mode == RenderingMode::Unnamed5) {
        pScene->renderFlags |= RmScene::RenderFlag_Bit20;
    } else {
        pScene->renderFlags &= ~RmScene::RenderFlag_Bit20;
    }
    RmBf0* pBf0 = pScene->pBf0;
    const bool onlyBit20 = (pScene->renderFlags & RmScene::RenderFlag_Bits20And21) == RmScene::RenderFlag_Bit20;
    pBf0->flags = (pBf0->flags & ~0xcu) | (onlyBit20 ? 0xcu : 0x4u);
    SetBf0Mode(pScene->pBf0, mode != RenderingMode::Unnamed5);
    SetBf0Level(pScene->pBf0, mode == RenderingMode::Unnamed5 ? 1 : 0);

    const f32 groundAlpha = (mode == RenderingMode::Dungeon || mode == RenderingMode::Unnamed6) ? 1.0f : 0.0f;
    pScene->pSkySource->groundColor = {0.0f, 0.0f, 0.0f, groundAlpha};
    pScene->pSky->groundColor = {0.0f, 0.0f, 0.0f, groundAlpha};

    SetCubeCullFar(pScene, globals);
    SetExposureEnv(pScene, 0.0f, 1.0f, 1.0f, globals);
    pScene->rainExposureRate = 0.0f;
    pScene->blendWeight = 0.0f;
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_cloud_ratio", 1.0f);
    if (!(pScene->flags1178 & 0xcu)) SetDepthShadowParams(pScene, 1.0f, 0.0f, globals);

    pMain->pObj1a70->unk1d0 = mode == RenderingMode::Unnamed5 ? 0 : 6;
    pScene->pLocalShadow->unkC04 = mode == RenderingMode::Dungeon ? 1 : (mode == RenderingMode::Unnamed6 ? 2 : 0);
    pScene->pLocalShadow->unkC00 = 1;
    globals.pGsys->unkEea0 = (mode == RenderingMode::Dungeon || mode == RenderingMode::Unnamed6) ? 1 : 0;
    ResetC00(pScene->pC00);

    const f32 splitRatio = mode == RenderingMode::Unnamed5 ? 0.01f : 0.1f;
    for (s32 i = 0; i < pMain->GetViewCount(); ++i) {
        RmCascadeOwner* pCascades = pScene->pCascades;
        pCascades->pRecords[static_cast<u32>(i) < pCascades->count ? i : 0].splitRatio = splitRatio;
    }
    if (RmC28* pC28 = pScene->pC28) pC28->enable = mode != RenderingMode::Unnamed5 ? 1 : 0;
    pScene->flagsE2c |= 3u;
    pScene->pB88->flags &= ~1u;
    pScene->pLocalShadow->unkBfe = 0;
    ApplySceneBancShadowSetting(pScene, globals);
}

// ---- Shadow cascade pass keys -----------------------------------------------

u32 GetPassQueueIndex(s32 index, u16 viewUnk54dc) {
    if (static_cast<u32>(index) <= 0x20u) {
        const u64 bit = 1ull << static_cast<u32>(index);
        if (bit & kQueue1Indices) return 1u;
        if (bit & kQueue5Indices) return (viewUnk54dc & ShadowViewElement::Flag_Queue5ForIndices5And6) ? 5u : 0u;
        if (static_cast<u32>(index) == static_cast<u32>(kQueue2Index)) return 2u;
    }
    const u32 q3 = (index == kQueue3Index) ? 3u : 0u;
    return static_cast<u32>(index) < static_cast<u32>(kQueue4Below) ? 4u : q3;
}

void InitDepthShadowCascadePassKey(const ShadowModule& mod, CascadePassKey& key, const ShadowViewElement& view,
                                   u32 cascadeIndex, u32 flags, const PassKeyConstants& constants) {
    const u32 v = view.viewSlot;
    const u32 idx = mod.shadowCount > v ? v : 0u;
    const SunShadowPassInfo& f = mod.pShadows[idx];
    const u16 modFlags = mod.flags;

    key.registeredMask = 0;
    key.unk28 = 1;
    u64 passFlags = (modFlags & ShadowModuleFlag::NoDepthClamp) == 0
                        ? (ShadowKeyPassFlag::CascadeBase | ShadowKeyPassFlag::DepthClamp)
                        : ShadowKeyPassFlag::CascadeBase;
    passFlags = (passFlags & ~(1ull << ShadowKeyPassFlag::Bit19)) |
                (((static_cast<u64>(modFlags) >> ShadowModuleFlag::KeyBit19Source) & 1u) << ShadowKeyPassFlag::Bit19);
    const u32 cascades = (modFlags & ShadowModuleFlag::AllCascades) == 0 ? (1u << (cascadeIndex & 31u)) : kItemMaskAll;

    key.viewIndex = cascadeIndex + kCascadeViewBase;
    key.unk0c = kNoUnk0c;
    key.unk10 = 0;
    key.itemMask = (flags & 1u) ? kItemMaskSecondary : cascades;
    key.passByte = kSunShadowPassByte;
    key.unk14 = 2;
    key.unk3c[0] = 1.0f;
    key.unk3c[1] = 1.0f;
    key.unk3c[2] = 1.0f;
    key.unk3c[3] = 1.0f;
    key.passFlags = passFlags;
    key.queueIndex = 0xffffffffull;
    key.name = constants.name;
    key.scissor[0] = std::numeric_limits<f32>::max();
    key.scissor[1] = std::numeric_limits<f32>::max();
    key.scissor[2] = -std::numeric_limits<f32>::max();
    key.scissor[3] = -std::numeric_limits<f32>::max();
    key.unk88 = constants.keyVtable + 0x10u;
    key.depthNear = 0.0f;
    key.depthFar = 1.0f;
    key.viewport[0] = std::numeric_limits<f32>::max();
    key.viewport[1] = std::numeric_limits<f32>::max();
    key.viewport[2] = -std::numeric_limits<f32>::max();
    key.viewport[3] = -std::numeric_limits<f32>::max();
    key.unkB8 = 0;
    key.unkB9 = 0;
    key.unkB0 = 0;
    key.jobHintMode = 0;
    key.unkA0 = constants.unkA0;
    key.unk60 = 0;
    key.unk68 = 0;
    key.cascade = static_cast<s32>(cascadeIndex);
    key.maskFunction = constants.maskVtable + 0x10u;
    key.unk58 = 0;
    key.unk30 = -1;
    key.passKind = static_cast<s32>(cascadeIndex + kCascadePassKindBase);

    s32 w = f.mapWidth;
    s32 h = f.mapHeight;
    key.scissor[2] = static_cast<f32>(static_cast<u32>(MaxZero(w)));
    key.scissor[3] = static_cast<f32>(static_cast<u32>(MaxZero(h)));
    key.scissor[0] = static_cast<f32>(MinZero(w));
    key.scissor[1] = static_cast<f32>(MinZero(h));

    w = f.mapWidth;
    h = f.mapHeight;
    key.unkA0 = constants.unkA0;
    key.depthNear = 0.0f;
    key.depthFar = 1.0f;
    key.viewport[2] = static_cast<f32>(static_cast<u32>(MaxZero(w)));
    key.viewport[3] = static_cast<f32>(static_cast<u32>(MaxZero(h)));
    key.viewport[0] = static_cast<f32>(MinZero(w));
    key.viewport[1] = static_cast<f32>(MinZero(h));

    key.unkB0 = 0;
    key.unkB9 = 0;
    key.jobHintMode = 1u;
    key.unk10 = 8u;
    key.unkB8 = f.unk488 != 0 ? kUnkB8Set : kUnkB8Clear;
}

void InitRenderPassDescCascade(ShadowPipeline& pipeline, const ShadowModule& mod, ShadowViewElement& view,
                               s32 index, const PassKeyConstants& constants) {
    const u32 q = GetPassQueueIndex(index, view.unk54dc);
    const s64 s = view.queueSet;
    const s32 set = pipeline.queueSetCount > static_cast<u32>(s) ? static_cast<s32>(s) : 0;
    ShadowPassQueue& queue = pipeline.pQueueSets[set].queues[q];

    CascadePassKey key{};
    nn::util::FillMemory(&key, 0, sizeof(key));
    InitDepthShadowCascadePassKey(mod, key, view, static_cast<u32>(index - 1), 0u, constants);

    const u32 registered = queue.registeredMask;
    const u32 mask = key.itemMask;
    key.registeredMask = registered;
    bool present = (queue.presentMask & mask) != 0;
    if (queue.recordCount <= 0) present = false;
    if (!present) return;

    const s64 i = index;
    if (!(pipeline.passEnable[i] & ShadowPipeline::Flag_Register)) return;
    if (key.passFlags & ShadowKeyPassFlag::RegisterQueue) queue.registeredMask = registered | mask;

    ShadowPassEntry& entry = view.passes[i];
    nn::util::CopyMemory(&entry.key, &key, sizeof(key));
    entry.flags |= ShadowPassEntry::Flag_On;

    if (!((pipeline.unk3b15 >> ShadowPipeline::JobsOnBit3b15) & 1u)) return;
    if (!(pipeline.passEnable[i] & ShadowPipeline::Flag_Jobs)) return;
    if (pipeline.jobList == 0) return;
    if (!((pipeline.unk3b19 >> ShadowPipeline::JobsOnBit3b19) & 1u)) return;
    if ((entry.key.itemMask & ~queue.requiredMask) != 0) return;

    u32 n = SafeDivU32(static_cast<u32>(queue.recordCount), pipeline.recordsPerJob);
    n = static_cast<s32>(n) < pipeline.maxJobs ? n : static_cast<u32>(pipeline.maxJobs);
    if (n == 0) return;

    s32 count = queue.recordCount;
    const s32 total = queue.recordCount;
    const s32 last = static_cast<s32>(n) - 1;
    if (static_cast<s64>(static_cast<s32>(n)) - 1 < 0) return;
    const s32 chunk = SafeDivS32(total, static_cast<s32>(n));
    const s32 remainder = static_cast<s32>(static_cast<u32>(total) - static_cast<u32>(chunk) * n);
    count = SafeDivS32(count, static_cast<s32>(n));
    const f32 tenth = kTenth;

    s32 start = 0;
    for (s32 j = 0; j < static_cast<s32>(n); ++j) {
        u32 e = pipeline.entryCounter;
        pipeline.entryCounter = e + 1u;
        const s32 extra = (last == j) ? remainder : 0;
        if (e >= pipeline.entryLimit) e = 0;
        count = static_cast<s32>(static_cast<u32>(extra) + static_cast<u32>(count));
        ShadowJobEntry& job = pipeline.pEntries[static_cast<s32>(e)];
        const f32 scaled = static_cast<f32>(count) * tenth;
        const s32 half = static_cast<s32>(static_cast<u32>(count) + (static_cast<u32>(count) >> 31)) >> 1;
        const u32 times10 = (static_cast<u32>(count) + (static_cast<u32>(count) << 2)) << 1;
        job.pView = &view;
        job.pQueue = &queue;
        job.pKey = &entry.key;
        job.start = start;
        job.count = count;
        const u32 mode = entry.key.jobHintMode;
        const u32 t = FloatToU32Sat(scaled);
        u32 hint = (mode == ShadowJobHintMode::Times10) ? times10 : static_cast<u32>(count);
        hint = (mode == ShadowJobHintMode::Half) ? static_cast<u32>(half) : hint;
        hint = (mode == ShadowJobHintMode::Tenth) ? t : hint;
        job.hint = hint;
        const u32 p = pipeline.pointerCounter;
        pipeline.pointerCounter = p + 1u;
        if (static_cast<s32>(p) < pipeline.pointerLimit) {
            pipeline.ppPointers[static_cast<s32>(p)] = &job;
        }
        start = static_cast<s32>(static_cast<u32>(count) + static_cast<u32>(start));
    }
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

}  // namespace gsys
