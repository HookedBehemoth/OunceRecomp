#include "gsys/gsys_Env.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

inline u32 FloatToBits(f32 v) { return __builtin_bit_cast(u32, v); }
inline f32 BitsToFloat(u32 u) { return __builtin_bit_cast(f32, u); }
inline bool IsNaN(f32 v) { return (FloatToBits(v) & 0x7fffffffu) > 0x7f800000u; }
inline f32 NegFloat(f32 v) { return BitsToFloat(FloatToBits(v) ^ 0x80000000u); }
inline f32 AbsFloat(f32 v) { return BitsToFloat(FloatToBits(v) & 0x7fffffffu); }

template <typename T>
inline T LoadAt(const void* pBase, usize off) {
    T v{};
    nn::util::CopyMemory(&v, static_cast<const u8*>(pBase) + off, sizeof(T));
    return v;
}

template <typename T>
inline void StoreAt(void* pBase, usize off, T v) {
    nn::util::CopyMemory(static_cast<u8*>(pBase) + off, &v, sizeof(T));
}

inline f32 MinNum(f32 a, f32 b) {
    if (IsNaN(a)) return b;
    if (IsNaN(b)) return a;
    return a < b ? a : b;
}

inline bool StringEqual(const char* a, const char* b) {
    if (a == b) return true;
    if (!a || !b) return false;
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

// ---- Rendering mode internal helpers ----------------------------------------

inline RmModelScene* GetMainScene(const RenderingModeGlobals& g) {
    return *g.pRoot->ppMainScene;
}

void SetBf0Mode(RmBf0* pObj, u32 w1) {
    RmBf0Inner* pIn = pObj->pInner;
    if (w1 & 1u) {
        pIn->unkB = 1;
        pObj->flags40 &= 0xffffffbfu;
    } else {
        pIn->unkB = 7;
        pObj->flags40 |= 0x40u;
    }
}

void SetBf0Level(RmBf0* pObj, u32 w1) {
    static constexpr u32 kTable[4] = {0x3e4ccccdu, 0x3ecccccdu, 0u, 0u};
    const u8 old = pObj->unk38;
    pObj->unk38 = static_cast<u8>(w1);
    const bool leave = (w1 != 2u) && (old == 2u);
    if ((w1 & 0xffu) <= 2u) pObj->unk1c = BitsToFloat(kTable[w1 & 3u]);
    if (leave) pObj->unk18 = pObj->unk1c;
}

void SetCubeCullFar(RmScene* pScene, const RenderingModeGlobals& g) {
    RmCubeCull* pObj = GetMainScene(g)->pCubeCull;
    if (!pObj) return;
    const f32 farDist = g.pGraphics[0x2e5] == 0 ? BitsToFloat(0x42340000u) : BitsToFloat(0x42c80000u);
    pObj->farDistance = farDist;
    RmCubeFar* pCf = pScene->pCubeFar;
    const f32 v = pCf->GetCubeFarFadeRange();
    f32 a = farDist - v;
    if (a < 0.0f) a = 0.0f;
    f32 b = a + BitsToFloat(0x3c23d70au);
    b = b > farDist ? b : farDist;
    pCf->nearFade = a;
    pCf->farFade = b;
}

void SetParamLocked(RmScene* pScene, RmParamSet* pSet, const char* pName, f32 value) {
    if (!pSet) return;
    pScene->LockParams();
    const s32 ctx = pScene->paramContext;
    const s32 idx = pSet->FindParam(ctx, pName);
    if (idx != -1) pSet->SetParam(ctx, idx, value);
    pScene->UnlockParams();
}

void SetDepthShadowWords(RmScene* pScene, f32 s0, f32 s1, const RenderingModeGlobals& g) {
    RmModelScene* pMain = GetMainScene(g);
    if (!pMain) return;
    const f32 off = 1.0f - s0;
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_depth_shadow_off", off);
    const f32 scale = 1.0f - s1;
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_depth_shadow_scale", scale);
    if (pMain->GetViewCount() < 1) return;
    s64 k = 0;
    do {
        const u64 i = static_cast<u64>(k) < pMain->viewRecordCount ? static_cast<u64>(k) : 0ull;
        const u8* pRec = pMain->pViewRecords + i * 0x5548u;
        u8* pObj = LoadAt<u8*>(LoadAt<const u8*>(pRec, 0x5f8), 0x100);
        if (pObj) {
            StoreAt(pObj, 0x40, scale);
            StoreAt(pObj, 0x44, off);
        }
        ++k;
    } while (k < static_cast<s64>(pMain->GetViewCount()));
}

void ResetC00(RmC00* pC) {
    s32 n = pC->count318;
    pC->unk330 = 0;
    pC->unk328 = 0;
    if (n >= 1) {
        for (u64 i = 0; i < static_cast<u64>(static_cast<u32>(n)); ++i) pC->pArray320[i] = 0;
    }
    n = pC->count338;
    pC->unk32c = 0;
    pC->unk350 = 0;
    pC->unk348 = 0;
    if (n >= 1) {
        for (u64 i = 0; i < static_cast<u64>(static_cast<u32>(n)); ++i) pC->pArray340[i] = 0;
    }
    n = pC->count358;
    pC->unk34c = 0;
    pC->unk370 = 0;
    pC->unk368 = 0;
    if (n >= 1) {
        for (u64 i = 0; i < static_cast<u64>(static_cast<u32>(n)); ++i) pC->pArray360[i] = 0;
    }
    pC->unk36c = 0;
    pC->flags3a4 |= 1u;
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
constexpr u32 kFltMaxBits = 0x7f7fffffu;
constexpr u32 kNegFltMaxBits = 0xff7fffffu;
constexpr u8 kUnkB8Set = 0x5au;
constexpr u8 kUnkB8Clear = 0x5cu;
constexpr u32 kTenthBits = 0x3dcccccdu;

inline s32 MaxZero(s32 w) { return static_cast<s32>(static_cast<u32>(w) & ~static_cast<u32>(w >> 31)); }
inline s32 MinZero(s32 w) { return static_cast<s32>(static_cast<u32>(w) & static_cast<u32>(w >> 31)); }
inline u32 SafeDivU32(u32 a, u32 b) { return b == 0 ? 0u : (a / b); }
inline s32 SafeDivS32(s32 a, s32 b) {
    if (b == 0) return 0;
    if (a == static_cast<s32>(0x80000000u) && b == -1) return static_cast<s32>(0x80000000u);
    return a / b;
}
inline u32 FloatToU32Sat(f32 v) {
    if (IsNaN(v) || v <= -1.0f) return 0u;
    if (v >= 4294967296.0f) return 0xffffffffu;
    return v < 0.0f ? 0u : static_cast<u32>(v);
}

// ---- LookAt & light basis helpers -------------------------------------------

constexpr u32 kUnitEpsilonBits = 0x29cccccdu;
constexpr u32 kNegRescaleBits = 0x9f13cd3bu;
constexpr u32 kRescaleBits = 0x1f13cd3bu;
constexpr u32 kParallelBits = 0x34000000u;
constexpr u32 kInfBits = 0x7f800000u;
constexpr f32 kIdentity34[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

void UnitXyz(f32 x, f32 y, f32 z, f32& ox, f32& oy, f32& oz) {
    const f32 len = nn::util::Sqrt(z * z + (y * y + x * x));
    if (len <= BitsToFloat(kUnitEpsilonBits)) {
        ox = oy = oz = 0.0f;
    } else if (len == BitsToFloat(kInfBits)) {
        const f32 k = BitsToFloat(kRescaleBits);
        const f32 sx = x * k, sy = y * k, sz = z * k;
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
    if (len <= BitsToFloat(kUnitEpsilonBits)) {
        ox = oy = oz = 0.0f;
    } else if (len == BitsToFloat(kInfBits)) {
        const f32 k = BitsToFloat(kNegRescaleBits);
        const f32 sy = y * k, sx = x * k, sz = z * k;
        const f32 inv = 1.0f / nn::util::Sqrt(sz * sz + (sx * sx + sy * sy));
        ox = sx * inv;
        oy = sy * inv;
        oz = sz * inv;
    } else {
        const f32 inv = 1.0f / len;
        ox = inv * NegFloat(x);
        oy = inv * NegFloat(y);
        oz = inv * NegFloat(z);
    }
}

void ViewEye(const f32 m[12], f32 e[3]) {
    for (s32 i = 0; i < 3; ++i) {
        const f32 a = NegFloat(m[7] * m[4 + i]);
        const f32 b = a - m[i] * m[3];
        e[i] = NegFloat(m[8 + i]) * m[11] + b;
    }
}

void ChooseUp(const f32 d[3], const f32 u[3], f32 out[3]) {
    const f32 kx = d[1] * u[2] - u[1] * d[2];
    const f32 ky = d[2] * u[0] - u[2] * d[0];
    const f32 kz = d[0] * u[1] - u[0] * d[1];
    if (nn::util::Sqrt(kz * kz + (kx * kx + ky * ky)) < BitsToFloat(kParallelBits)) {
        const bool horizontal = nn::util::Sqrt(d[0] * d[0] + d[2] * d[2]) > AbsFloat(d[1]);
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
    if (len <= BitsToFloat(kUnitEpsilonBits)) {
        cam.up[0] = cam.up[1] = cam.up[2] = 0.0f;
    } else if (len == BitsToFloat(kInfBits)) {
        const f32 k = BitsToFloat(kRescaleBits);
        const f32 sy = uy * k, sx = ux * k, sz = uz * k;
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

s32 RmParamSet::FindParam(s32, const char* pName) const {
    if (!pEntries || !pName) return -1;
    for (s32 i = 0; i < entryCount; ++i) {
        if (StringEqual(pEntries[i].pName, pName)) return i;
    }
    return -1;
}

void RmParamSet::SetParam(s32, s32 index, f32 value) {
    if (!pEntries || index < 0 || index >= entryCount) return;
    pEntries[index].value = value;
}

// ---- Rendering mode & banc shadow settings ----------------------------------

void ResetSunShadowQuality(RmShadowQuality* pQuality, u8 qualityClass) {
    const f32 c0 = pQuality->unkC0 + 0.5f;
    pQuality->qualityClass = qualityClass;
    StoreAt(pQuality, 0x60, u32{0});
    StoreAt(pQuality, 0x58, u64{0x3f8000003f800000ull});
    StoreAt(pQuality, 0x28, u64{0x3ca3d70a3d4ccccdull});
    StoreAt(pQuality, 0x30, u64{0x3f8000003f800000ull});
    StoreAt(pQuality, 0x38, u64{0x3d4ccccd00000000ull});
    StoreAt(pQuality, 0x40, u64{0x3f8000003d23d70aull});
    StoreAt(pQuality, 0x48, u64{0x3f800000ull});
    StoreAt(pQuality, 0x50, u64{0x3f8000003f800000ull});
    StoreAt(pQuality, 0x70, u64{0x3f800000ull});
    pQuality->unk6c = c0;
    StoreAt(pQuality, 0xdc, u32{0x3e19999au});
    StoreAt(pQuality, 0x64, u64{0x3e23d70a42480000ull});
    StoreAt(pQuality, 0xb0, u64{0x4320000043200000ull});
    StoreAt(pQuality, 0xb8, u32{0x42c80000u});
}

void CalcEulerRotationRows(f32 out[3][4], const f32 angles[3]) {
    f32 sn[3], cs[3];
    for (s32 i = 0; i < 3; ++i) nn::util::SinCos(&sn[i], &cs[i], angles[i]);
    const f32 s6 = sn[1] * sn[0];
    const f32 s16 = sn[2] * cs[0];
    const f32 s3a = cs[2] * cs[0];
    const f32 s17 = cs[1] * cs[2];
    const f32 s18 = cs[1] * sn[2];
    out[0][3] = 0.0f;
    out[1][3] = 0.0f;
    out[2][3] = 0.0f;
    const f32 s19 = s6 * cs[2] - s16;
    const f32 s0a = sn[0] * cs[2];
    const f32 s6b = s6 * sn[2] + s3a;
    const f32 s3b = sn[1] * s3a;
    const f32 s0b = s16 * sn[1] - s0a;
    const f32 s3c = sn[2] * sn[0] + s3b;
    out[1][0] = s18;
    out[1][1] = s6b;
    out[0][0] = s17;
    out[0][1] = s19;
    out[1][2] = s0b;
    out[2][0] = NegFloat(sn[1]);
    out[2][1] = cs[1] * sn[0];
    out[0][2] = s3c;
    out[2][2] = cs[1] * cs[0];
}

void SetExposureEnv(RmScene* pScene, f32 ev, f32 s1, f32 s2, const RenderingModeGlobals& globals) {
    RmModelScene* pMain = GetMainScene(globals);
    if (pMain) {
        const u64 flags = pScene->renderFlags;
        pScene->ev = ev;
        pScene->exposureDac = s1;
        RmC00* pC = pScene->pC00;
        pScene->exposureDb0 = (flags & 0x1000u) == 0 ? s2 : s1;
        const u8 b = pC->flags3a0;
        pC->ev2fc = ev;
        if (!(b & 4u)) pC->ev378 = ev;
    }
    if (RmParamSet* pSet = pScene->pParams978) {
        pScene->LockParams();
        const s32 ctx = pScene->paramContext;
        const s32 idx = pSet->FindParam(ctx, "p_dynamic_exposure");
        if (idx != -1) {
            pSet->SetParam(ctx, idx, MinNum(ev * BitsToFloat(0x3d638e39u) + BitsToFloat(0x3de38e39u), 1.0f));
        }
        pScene->UnlockParams();
    }
    const s32 n = pMain->GetViewCount();
    if (n < 1) return;
    for (u64 k = 0; k != static_cast<u64>(static_cast<u32>(n)); ++k) {
        const u64 i = k < pScene->itemCount ? k : 0ull;
        auto* pItem = reinterpret_cast<RmItem*>(pScene->pItems + i * 0x8d0u);
        pItem->exposure[0] = pScene->exposureDb0;
        const f32 dac = pScene->exposureDac;
        pItem->exposure[1] = dac;
        pItem->exposure[2] = pScene->exposureDb0 / dac;
        pItem->exposure[3] = pScene->ev;
    }
}

void ApplySceneBancShadowSetting(RmScene* pScene, const RenderingModeGlobals& globals) {
    pScene->pShadowBoxes->Reset();
    pScene->unk15f1 = 0;
    const RmBancShadowSetting* pSet = globals.pBancShadowSetting;
    if (!pSet) return;

    {
        RmByteAt<0x318>* pC08 = pScene->pC08;
        pC08->value = static_cast<u8>((pC08->value & 0xfeu) | pSet->ssEnable);
    }
    pScene->pQuality->unk8a = pSet->quality8a;
    pScene->cloudShadowFadeInStart = pSet->cloudFadeInStart;
    pScene->cloudShadowFadeInRange = pSet->cloudFadeInRange;
    if (pSet->lodBit0 == 1u) pScene->lodFlags |= 1u;
    else pScene->lodFlags &= ~1u;
    if (pSet->lodBit2 == 1u) pScene->lodFlags |= 4u;
    else pScene->lodFlags &= ~4u;
    pScene->unk11d4 = pSet->unk11d4;
    nn::util::CopyMemory(pScene->unk11bc, pSet->unk11bc, 12);
    nn::util::CopyMemory(pScene->unk11c8, pSet->unk11c8, 12);
    {
        pScene->staticDepthShadowOn = pSet->staticDepthShadowOn;
        RmLocalShadow* pD = pScene->pLocalShadow;
        pD->flagsC0c = (pD->flagsC0c & ~(1u << 20)) | (static_cast<u32>(pSet->localBit20 & 1u) << 20);
        pD->unkBb8 = pSet->localBb8;
        pD->unkBb4 = pSet->localBb4;
        pD->flagsC0c = (pD->flagsC0c & ~(1u << 21)) | (static_cast<u32>(pSet->localBit21 & 1u) << 21);
        pD->unkBb0 = pSet->localBb0;
        pD->unkBac = pSet->localBac;
        pD->unkC2c = pSet->localC2c;
        pD->flagsC0c = (pD->flagsC0c & ~(1u << 19)) | (static_cast<u32>(pSet->localBit19 & 1u) << 19);
        pD->flagsC0c = (pD->flagsC0c & ~(1u << 14)) | (static_cast<u32>(pSet->localBit14 & 1u) << 14);
    }

    const RmShadowBoxGroup* pHead = pSet->pBoxGroups;
    s32 ng = 0;
    for (const RmShadowBoxGroup* q = pHead; q; q = q->pNext) ++ng;
    for (s32 k = ng - 1; k >= 0; --k) {
        const RmShadowBoxGroup* pGrp = pHead;
        for (s32 i = 0; i < k && pGrp; ++i) pGrp = pGrp->pNext;
        if (!pGrp) break;
        if (pGrp->count == 0) continue;
        s32 i = 0;
        do {
            const RmShadowBoxDesc& item = *pGrp->ppItems[i];
            RmShadowBox rec{};
            rec.vtable = globals.shadowBoxVtable;
            rec.unk08 = -1;
            rec.unk0c = 0;
            rec.unk10 = 0;
            nn::util::CopyMemory(rec.value14, item.value14, 12);
            rec.value20 = item.value20;

            f32 m[3][4];
            CalcEulerRotationRows(m, item.rotation);

            f32 row0[4], row1[4], row2[4];
            const f32 t0[4] = {0, 0, 0, item.translation[0]};
            const f32 t1[4] = {0, 0, 0, item.translation[1]};
            const f32 t2[4] = {0, 0, 0, item.translation[2]};
            for (s32 j = 0; j < 4; ++j) {
                const f32 v3 = m[0][j] * 0.0f;
                const f32 v0 = 0.0f * m[2][j] + (0.0f * m[1][j] + m[0][j]);
                row0[j] = v0 + t0[j];
                const f32 v4 = 0.0f * m[2][j] + (m[1][j] + v3);
                const f32 v3b = 0.0f * m[1][j] + v3;
                const f32 v1 = v3b + m[2][j];
                row1[j] = v4 + t1[j];
                row2[j] = v1 + t2[j];
            }
            const f32 e2x = item.extent[0] + item.extent[0];
            const f32 e2y = item.extent[1] + item.extent[1];
            const f32 e2z = item.extent[2] + item.extent[2];
            rec.matrix[0][0] = e2x * row0[0];
            rec.matrix[0][1] = e2y * row0[1];
            rec.matrix[0][2] = e2z * row0[2];
            rec.matrix[0][3] = row0[3];
            rec.matrix[1][0] = e2x * row1[0];
            rec.matrix[1][1] = e2y * row1[1];
            rec.matrix[1][2] = e2z * row1[2];
            rec.matrix[1][3] = row1[3];
            rec.matrix[2][0] = e2x * row2[0];
            rec.matrix[2][1] = e2y * row2[1];
            rec.matrix[2][2] = e2z * row2[2];
            rec.matrix[2][3] = row2[3];
            nn::util::CopyMemory(rec.extent, item.extent, 12);
            rec.unk60 = 0;
            rec.unk64 = 1.0f;
            rec.unk68 = 0;
            rec.unk6c = -1.0f;

            RmShadowBox* pDst = pScene->pShadowBoxes->AllocBox();
            if (pDst) {
                nn::util::CopyMemory(reinterpret_cast<u8*>(pDst) + 8,
                                     reinterpret_cast<const u8*>(&rec) + 8, 0x68);
            }
            ++i;
        } while (i < pGrp->count);
    }

    pScene->pShadowBoxes->unkE8 = pSet->listE8;
    pScene->unk15f1 = pSet->unk15f1;
    pScene->pB00->value = pSet->b00;
    pScene->causticsOverride = pSet->causticsOverride;
    pScene->causticsFrameCycleOverride = pSet->causticsFrameCycle;
    nn::util::CopyMemory(pScene->causticsDirOverride, pSet->causticsDir, 12);
}

void ApplySceneRenderingMode(RmScene* pScene, const RenderingModeGlobals& globals) {
    if (!(LoadAt<u8>(pScene, 0xe20) & 2u)) return;
    const u32 m = globals.pGraphics[0x2e5];
    RmModelScene* pMain = GetMainScene(globals);
    RmGate968* pGate = pScene->pGate968;
    f32 v;
    if (pGate) {
        pGate->value = 0xffu;
        if (RmL2ed8* pObj = pMain->pObj2ed8) {
            pObj->flags = static_cast<u8>((pObj->flags & 0xfdu) | 2u);
        }
        if (m == 0) {
            v = 1.0f;
        } else {
            if (m == 3) pGate->value = 0;
            v = 0.0f;
        }
    } else {
        v = (m == 0) ? 1.0f : 0.0f;
    }
    pScene->unkDb4 = v;
    if (RmModelScene* pMain2 = GetMainScene(globals)) {
        pMain2->pObj19c0->unk5c4 = v;
        pMain2->pObj19c0->unk5c8 = v;
    }
    u32 w22, w21;
    if (m == 1 || m == 6) {
        ResetSunShadowQuality(pScene->pQuality, 1);
        w22 = 1;
        w21 = 0;
    } else if (m == 5) {
        ResetSunShadowQuality(pScene->pQuality, 2);
        w22 = 0;
        w21 = 1;
    } else if (m == 4) {
        ResetSunShadowQuality(pScene->pQuality, 2);
        w22 = 0;
        w21 = 0;
    } else {
        ResetSunShadowQuality(pScene->pQuality, 0);
        w22 = 0;
        w21 = 1;
    }
    pScene->pC00->unk398 = w22;
    pMain->pShadowParams->cascadesOn = static_cast<u8>(w21);
    pScene->unkDc8 = (m == 1) ? 0.0f : 1.0f;
    pScene->pC60->flags290 |= 1u;
    pScene->unk1555 = (m == 1) ? 1u : 0u;
    const bool bit = (m <= 5u) && (((1u << (m & 31u)) & 0x34u) != 0);
    u64 flags = pScene->renderFlags;
    flags = bit ? (flags | 0x100000ull) : (flags & ~0x100000ull);
    RmBf0* pBf0 = pScene->pBf0;
    pScene->renderFlags = flags;
    pBf0->flags40 = (pBf0->flags40 & 0xfffffff3u) | ((flags & 0x300000ull) == 0x100000ull ? 0xcu : 4u);
    const u32 not5 = (m != 5u) ? 1u : 0u;
    const u32 is5 = (m == 5u) ? 1u : 0u;
    SetBf0Mode(pScene->pBf0, not5);
    SetBf0Level(pScene->pBf0, is5);
    const f32 ga = (m == 6u || m == 1u) ? 1.0f : 0.0f;
    RmSkyGround* skies[2] = {pScene->pSkySource, pScene->pSky};
    for (s32 si = 0; si < 2; ++si) {
        skies[si]->groundRg = 0;
        skies[si]->groundB = 0;
        skies[si]->groundA = ga;
    }
    SetCubeCullFar(pScene, globals);
    SetExposureEnv(pScene, 0.0f, 1.0f, 1.0f, globals);
    pScene->rainExposureRate = 0.0f;
    pScene->blendWeight = 0.0f;
    SetParamLocked(pScene, pScene->pParams978, "p_dynamic_cloud_ratio", 1.0f);
    if (!(pScene->flags1178 & 0xcu)) SetDepthShadowWords(pScene, 1.0f, 0.0f, globals);

    u32 w9, w8;
    if (m == 5u) {
        pMain->pObj1a70->unk1d0 = 0;
        w9 = 0;
        w8 = 0;
    } else {
        pMain->pObj1a70->unk1d0 = 6;
        if (m == 1u) {
            w9 = 1;
            w8 = 1;
        } else if (m == 6u) {
            w9 = 2;
            w8 = 1;
        } else {
            w9 = 0;
            w8 = 0;
        }
    }
    pScene->pLocalShadow->unkC04 = w9;
    pScene->pLocalShadow->unkC00 = 1;
    globals.pGsys->unkEea0 = w8;
    ResetC00(pScene->pC00);

    if (pMain->GetViewCount() >= 1) {
        const f32 r = (m == 5u) ? BitsToFloat(0x3c23d70au) : BitsToFloat(0x3dcccccdu);
        s64 k = 0;
        do {
            RmCascadeOwner* pC = pScene->pCascades;
            const u64 i = static_cast<u64>(k) < pC->count ? static_cast<u64>(k) : 0ull;
            ++k;
            StoreAt(pC->pRecords + i * 0x7408u, 0x7364, r);
        } while (k < static_cast<s64>(pMain->GetViewCount()));
    }
    if (RmByteAt<0x1e8>* pC28 = pScene->pC28) pC28->value = static_cast<u8>(not5);
    pScene->flagsE2c |= 3u;
    pScene->pB88->value = static_cast<u8>(pScene->pB88->value & 0xfeu);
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
    key.scissor[0] = BitsToFloat(kFltMaxBits);
    key.scissor[1] = BitsToFloat(kFltMaxBits);
    key.scissor[2] = BitsToFloat(kNegFltMaxBits);
    key.scissor[3] = BitsToFloat(kNegFltMaxBits);
    key.unk88 = constants.keyVtable + 0x10u;
    key.depthNear = 0.0f;
    key.depthFar = 1.0f;
    key.viewport[0] = BitsToFloat(kFltMaxBits);
    key.viewport[1] = BitsToFloat(kFltMaxBits);
    key.viewport[2] = BitsToFloat(kNegFltMaxBits);
    key.viewport[3] = BitsToFloat(kNegFltMaxBits);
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
    const f32 tenth = BitsToFloat(kTenthBits);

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
    outView[3] = NegFloat(static_cast<f32>(tx));
    outView[4] = yx;
    outView[5] = yy;
    outView[6] = yz;
    outView[7] = NegFloat(static_cast<f32>(ty));
    outView[8] = zx;
    outView[9] = zy;
    outView[10] = zz;
    outView[11] = NegFloat(static_cast<f32>(tz));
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
