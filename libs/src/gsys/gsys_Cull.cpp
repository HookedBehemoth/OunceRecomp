#include "gsys/gsys_Cull.h"

#include <cmath>
#include <limits>

#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

constexpr f32 kDeviationEpsilon = 1e-7f;
constexpr f32 kDistanceRampScale = 0.02f;
constexpr u8 kOccluderTestBits = 0x06u;

s32 TruncateFloatToS32(f64 x) {
    if (std::isnan(x)) return 0;
    if (x >= static_cast<f64>(std::numeric_limits<s32>::max())) return std::numeric_limits<s32>::max();
    if (x <= static_cast<f64>(std::numeric_limits<s32>::min())) return std::numeric_limits<s32>::min();
    return static_cast<s32>(x);
}

f32 SidePlanesMax(const sead::Frustum& frustum, f32 vx, f32 vy, f32 vz) {
    f32 maxVal = -1e38f;
    for (s32 i = 0; i < 4; ++i) {
        const auto& p = frustum.sidePlanes[i];
        const f32 d = p.x * vx + p.y * vy + p.z * vz - p.w;
        if (std::isnan(d)) return d;
        if (i == 0 || d > maxVal) maxVal = d;
    }
    return maxVal;
}

bool TestBoxAgainstCascade(const ShadowCascadePlanes& planes, const f32 box[6]) {
    const f32* lo = box;
    const f32* hi = box + 3;
    for (s32 j = 0; j < planes.planeCount; ++j) {
        const f32* p = planes.planes[j < MaxCascadePlanes ? j : 0];
        const f32 x = p[0] > 0.0f ? lo[0] : hi[0];
        const f32 y = p[1] > 0.0f ? lo[1] : hi[1];
        const f32 z = p[2] > 0.0f ? lo[2] : hi[2];
        const f32 s = p[0] * x + p[1] * y + p[2] * z;
        if (s > p[3]) return false;
    }
    return true;
}

bool TestSphereAgainstCascade(const ShadowCascadePlanes& planes, const f32 sphere[4]) {
    const f32 cx = sphere[0];
    const f32 cy = sphere[1];
    const f32 cz = sphere[2];
    const f32 r = sphere[3];
    for (s32 j = 0; j < planes.planeCount; ++j) {
        const f32* p = planes.planes[j < MaxCascadePlanes ? j : 0];
        const f32 d = p[0] * cx + p[1] * cy + p[2] * cz - p[3];
        if (r < d) return false;
    }
    return true;
}

void StoreCascadeBits(ViewCullRecord& rec, u32 bits) {
    rec.mask = (rec.mask & ~CullViewMask::kCascades) | ((bits & 0xffu) << CullViewMask::kCascade0Bit);
}

s32 EvalSceneLodRule(InstanceViewRecord& rec, const LodQuery& query, const LodRuleConfig& cfg) {
    s32 lod = query.minLod;
    const SceneLodSettings* pS = query.pOwner;
    const s32 last = query.lodCount - 1;
    if (last <= 0) return lod;
    if ((pS->lodFlags & SceneLodFlag::kKeepStartLod) != 0) return lod;

    const u32 mask = rec.visibilityMask;
    const bool inCascade = ((static_cast<u8>(query.occluderBits) & kOccluderTestBits) != 0)
                               ? ((mask & CullViewMask::kCascade0) != 0)
                               : true;
    if ((mask & (CullViewMask::kView | CullViewMask::kCascade0)) == 0 || !inCascade) return last;

    if (!query.resourceReady || !query.pModelLod) return lod;
    const ModelLodParams* pQ = query.pModelLod;

    bool forceLast = false;
    switch (pQ->kind) {
        case 0: forceLast = (pS->forcedMaxKinds & SceneLodFlag::kForceKind0) != 0; break;
        case 1: forceLast = (pS->forcedMaxKinds & SceneLodFlag::kForceKind1) != 0; break;
        case 2: forceLast = (pS->forcedMaxKinds & SceneLodFlag::kForceKind2) != 0; break;
        case 3: forceLast = (pS->forcedMaxKinds & SceneLodFlag::kForceKind3) != 0; break;
        default: break;
    }
    if (forceLast) return query.lodCount;

    if (pQ->raiseStart == 1u && pQ->raisedStartLod > lod) {
        lod = pQ->raisedStartLod;
    }

    const s32 forced = static_cast<s32>(pQ->forcedLod);
    if (forced != NoForcedLod) {
        return forced < last ? forced : last;
    }

    const s32 kindSigned = static_cast<s32>(static_cast<s8>(pQ->kind));
    if (kindSigned != 3 && (pS->renderFlags & SceneLodFlag::kScreenSizeRule) != 0) {
        const f32 firstDev = pQ->maxDeviation[0];
        if (!(firstDev < 0.0f || std::isnan(firstDev))) {
            const f32 ps = rec.screenSize;
            if (ps > 1.0f) return lod;
            const f32 kindFactor =
                static_cast<u32>(kindSigned) < 4u ? pS->kindSizeFactor[kindSigned] : pS->kindSizeFactor[0];
            const f32 height = (pQ->flags & ModelLodFlag::kHandheld1080) != 0 ? 1080.0f : pS->screenHeight;
            if (lod >= last) return last;
            const f32 s = (height * ps) / (kindFactor * pS->screenScale);
            const f32 diam = query.sphere[3] * 2.0f;
            while (lod < last) {
                const u32 k = static_cast<u32>(lod);
                const f32 threshold = pQ->maxDeviation[k < MaxDeviationLods ? k : 0u];
                if (threshold < 0.0f) return lod;
                if (!(threshold < kDeviationEpsilon) && (diam / threshold) < s) return lod;
                ++lod;
            }
            return last;
        }
    }

    if ((pS->forcedMaxKinds & SceneLodFlag::kForceKind3) != 0) return query.lodCount;

    const f32 dist = query.pLodTable ? query.pLodTable->distance : 0.0f;
    const f32 stepScale = query.pLodTable ? query.pLodTable->stepScale : 0.0f;
    const f32 g1 = dist * kDistanceRampScale - 1.0f;
    const f32 s2 = pQ->startCoefficient * pS->startScale - 1.0f;
    f32 c = g1 > 1.0f ? 1.0f : g1;
    c = g1 < 0.0f ? 1.0f : (1.0f - c);
    const f32 v = (c * s2 + 1.0f) * dist + rec.viewDepth;

    f32 limit = pS->distanceLimit;
    if ((pQ->flags & ModelLodFlag::kFovyRule) != 0 && pS->fovy != 0.0f && pS->pModelLodParam != nullptr) {
        const f32 staticOff = *agl::utl::GetInheritedStaticOffset(pS->pModelLodParam, cfg.paramType, cfg.paramCast);
        const f32 fovyScale = *agl::utl::GetInheritedFovyScale(pS->pModelLodParam, cfg.paramType, cfg.paramCast);
        const f32 off = pS->distanceOffset + staticOff;
        limit = (fovyScale * (limit + off)) / pS->fovy - off;
    }

    if (v > limit) return lod;

    const s32 n = query.lodCount;
    const s32 cubeAdj = (pQ->flags & ModelLodFlag::kCubeMapLod) != 0 ? -1 : 0;
    const s32 n5 = (n < 5 ? n : 5) + cubeAdj;
    const f32 maxDistScale =
        pS->pModelLodParam
            ? *agl::utl::GetInheritedMaxLevelDistScale(pS->pModelLodParam, cfg.paramType, cfg.paramCast)
            : 1.0f;
    const f32 w0 = pQ->maxLevelScale * maxDistScale;
    const f32 w = n5 > 3 ? w0 * 3.0f : w0;
    const f32 x = stepScale * (limit - v);
    const f32 xs = x * static_cast<f32>(n5 - 2);
    const s32 t = TruncateFloatToS32(static_cast<f64>(xs) / static_cast<f64>(w) + 1.0);
    const s32 r = w < x ? (n5 - 1) : t;
    if (r > lod) lod = r;

    if (n < 6) return lod;
    const s32 nn = n + cubeAdj;
    if (lod == 1) return nn - 5;
    if (lod == 2) return nn - 3;
    if (lod == 3) return nn - 2;
    if (lod == 4) return nn - 1;
    return lod;
}

}  // namespace

void StoreInstanceLodNibble(CullInstance& inst, u8 lod, u32 view, u32 parity) {
    const u32 shift = (((parity & 1u) << 4) + (view << 2)) & 31u;
    const u32 mask = 0xfu << shift;
    const u32 val = static_cast<u32>(lod & 0xfu) << shift;
    if ((inst.lodNibbles & mask) != val) {
        inst.lodNibbles = (inst.lodNibbles & ~mask) | val;
        inst.flags = static_cast<u16>(inst.flags | CullInstanceFlag::kLodChanged);
    }
}

void AddVisibleListEntry(VisibleList& list, const CullInstance& inst, s32 view, u32 mask, u8 lod) {
    if (list.pEntries) {
        VisibleEntry& e = list.pEntries[list.count];
        e.visibilityMask = mask;
        e.lod = lod;
        e.unk20 = inst.unk80;
        e.unk00 = inst.unk10;
        const u32 h88 = inst.unk88;
        e.slot = static_cast<u16>(((h88 >> 2) & 3u) * static_cast<u32>(inst.unk84) + (h88 & 3u));
        e.unk08 = (inst.flags & CullInstanceFlag::kEntryFrom90) != 0 ? inst.unk90 : 0u;
        if (inst.pViewRecords) {
            e.queryBlock = inst.pViewRecords[view].queryBlock;
            e.querySlotCount = inst.pViewRecords[view].querySlotCount;
        }
    }
    ++list.count;
}

bool TestCubeSphere(const sead::Frustum& cam, const f32 sphere[4]) {
    const f32 x = sphere[0];
    const f32 y = sphere[1];
    const f32 z = sphere[2];
    const f32 r = sphere[3];
    const auto& c = cam.view44.m;
    const f32 px = c[0][0] * x + c[1][0] * y + c[2][0] * z + c[3][0];
    const f32 py = c[0][1] * x + c[1][1] * y + c[2][1] * z + c[3][1];
    const f32 pz = c[0][2] * x + c[1][2] * y + c[2][2] * z + c[3][2];
    const f32 negZ = -pz;
    if (cam.nearZ - r > negZ) return false;
    if (cam.farZ < negZ - r) return false;
    return SidePlanesMax(cam, px, py, pz) < r;
}

s32 AddCubeRecord(CubeFaceSet& set, const CubeShape& shape, u32 mask, u32 lod) {
    const s32 old = *set.pRecordCounter;
    *set.pRecordCounter = old + 1;
    CubeRecordBuffer& buf = *set.pRecordBuffer;
    if (buf.capacity <= old) return -1;

    const s32 idx = static_cast<u32>(old) < static_cast<u32>(buf.capacity) ? old : 0;
    CubeShadowRecord* pRec = &buf.pRecords[idx];
    const s32 key = shape.keyMiddle;

    pRec->pShape = &shape;
    pRec->faceMask = mask;
    pRec->reserved0c = 0;
    const u32 mid = static_cast<u32>(shape.sortSubKey) | (static_cast<u32>(key) << 8);
    pRec->key = (static_cast<u64>(shape.sortGroup) << 48) | (static_cast<u64>(mid) << 12);

    const u8 nib = shape.pModel->pParams->pMaterials[shape.materialIndex].stateClass;
    u32 h = (static_cast<u32>(shape.drawFlags) << 2) & 0x10u;
    h |= (lod & 0xfu) << 6;
    h |= (nib & 0xfu);
    pRec->lodMaterial = static_cast<u16>(h);

    const u32 sel = (nib & 6u) != 0 ? 1u : 0u;
    CubeKeyList& list = *set.pKeyLists[sel];
    const s32 slot = list.count++;
    list.ppEntries[slot] = pRec;
    return static_cast<s32>(sel);
}

u32 TestCascadeBox(const ShadowCullContext& ctx, f32 sizeMetric, u32 view, const f32 box[6], u32 mask) {
    if (!ctx.pShadows || ctx.shadowCount == 0) return 0;
    const SunShadowCullSet& set = ctx.pShadows[view < ctx.shadowCount ? view : 0u];
    if (set.cascadeCount < 1) return 0;

    u32 skip = 0xffu & ~mask;
    for (s32 k = 0; k < set.cascadeCount; ++k) {
        const u32 bit = (1u << (static_cast<u32>(k) & 31u)) & 0xffu;
        if ((skip & bit) != 0) continue;
        if (ctx.pCascadeSkipLimits && sizeMetric <= ctx.pCascadeSkipLimits[k]) skip |= bit;
    }

    u32 res = 0;
    for (u32 k = 0; k < static_cast<u32>(set.cascadeCount); ++k) {
        const u32 bit = 1u << (k & 31u);
        if ((bit & skip) != 0) continue;
        const ShadowCascadePlanes& planes = set.pCascadePlanes[k < set.planesCount ? k : 0u];
        if (TestBoxAgainstCascade(planes, box)) res |= bit;
    }
    return res;
}

u32 TestCascadeSphere(const ShadowCullContext& ctx, u32 view, u32 activeMask, const f32 sphere[4]) {
    if (!ctx.pShadows || ctx.shadowCount == 0) return 0;
    const SunShadowCullSet& set = ctx.pShadows[view < ctx.shadowCount ? view : 0u];
    if (set.cascadeCount < 1 || sphere[3] <= 0.0f) return 0;

    u32 skip = activeMask ^ 0xffu;
    for (s32 k = 0; k < set.cascadeCount; ++k) {
        const u32 bit = (1u << (static_cast<u32>(k) & 31u)) & 0xffu;
        if ((skip & bit) != 0) continue;
        if (ctx.pCascadeSkipLimits && ctx.pCascadeSkipLimits[k] >= 1.0f) skip |= bit;
    }

    u32 res = 0;
    for (u32 k = 0; k < static_cast<u32>(set.cascadeCount); ++k) {
        const u32 bit = 1u << (k & 31u);
        if ((bit & skip) != 0) continue;
        const ShadowCascadePlanes& planes = set.pCascadePlanes[k < set.planesCount ? k : 0u];
        if (TestSphereAgainstCascade(planes, sphere)) res |= bit;
    }
    return res & 0xdfu;
}

void TestModelSphereView(f32 viewZ, ViewCullRecord& rec, const f32 sphere[4], u32 cullFlags) {
    const CullView* pV = rec.pView;
    const u8 camIdx = rec.pModelParams->cameraIndex;
    const sead::Frustum& cam = *pV->ppCameras[camIdx];
    const GridOccluder* pOcc = (cullFlags & CullFlag::kOccluder) != 0 ? pV->pOccluder : nullptr;

    const f32 rad = sphere[3];
    bool culled = false;
    if (!pOcc) {
        if (cam.nearZ - rad > -viewZ) {
            culled = true;
        } else {
            const f32 vx = cam.view.m[0][0] * sphere[0] + cam.view.m[0][1] * sphere[1] + cam.view.m[0][2] * sphere[2] +
                           cam.view.m[0][3];
            const f32 vy = cam.view.m[1][0] * sphere[0] + cam.view.m[1][1] * sphere[1] + cam.view.m[1][2] * sphere[2] +
                           cam.view.m[1][3];
            culled = !(SidePlanesMax(cam, vx, vy, viewZ) < rad);
        }
    } else {
        const f32 d = rad - viewZ;
        if (cam.nearZ > d || std::isnan(cam.nearZ) || std::isnan(d)) {
            culled = true;
        } else {
            const f32 vx = cam.view.m[0][0] * sphere[0] + cam.view.m[0][1] * sphere[1] + cam.view.m[0][2] * sphere[2] +
                           cam.view.m[0][3];
            const f32 vy = cam.view.m[1][0] * sphere[0] + cam.view.m[1][1] * sphere[1] + cam.view.m[1][2] * sphere[2] +
                           cam.view.m[1][3];
            if (!(SidePlanesMax(cam, vx, vy, viewZ) < rad)) {
                culled = true;
            } else {
                const f32 nearest = -viewZ - rad;
                if (nearest < pOcc->minDepth) {
                    culled = false;
                } else {
                    const sead::Sphere3f viewSphere{{vx, vy, viewZ}, rad};
                    const u32 t = TestOccluderSphere(*pOcc, viewSphere, nearest);
                    if ((t & CullOccluderResult::kNotProvenVisible) == 0) {
                        culled = false;
                    } else if ((t & CullOccluderResult::kCellBits) != 0) {
                        rec.occluderBits |= (t & CullOccluderResult::kCellBits);
                        culled = false;
                    } else {
                        culled = true;
                    }
                }
            }
        }
    }

    if (culled) {
        const u32 keep = camIdx == 0 ? 0xfffffffcu : ~(1u << (camIdx & 31u));
        rec.mask &= keep;
    }

    if ((rec.fullMask & CullViewMask::kSecondCamera) != 0 && pV->pSecondCamera != nullptr) {
        if (!TestCubeSphere(*pV->pSecondCamera, sphere)) {
            rec.mask &= ~CullViewMask::kSecondCamera;
        }
    }
}

void CalcCascadeMaskSphere(f32 sizeMetric, ViewCullRecord& rec, const ShadowCullContext& ctx, const f32 sphere[4]) {
    if ((rec.flags & CullRecordFlag::kCascadeTest) == 0) return;
    if (!ctx.pShadows || ctx.shadowCount == 0 || sphere[3] <= 0.0f) {
        StoreCascadeBits(rec, 0u);
        return;
    }
    const u32 view = rec.pView->viewIndex;
    const SunShadowCullSet& set = ctx.pShadows[view < ctx.shadowCount ? view : 0u];
    u32 bits = 0;
    const u32 castMask = rec.pModelParams->cullBits;
    for (u32 k = 0; k < static_cast<u32>(set.cascadeCount); ++k) {
        const u32 bit = 1u << (k & 31u);
        if ((castMask & bit) == 0) continue;
        if (ctx.pCascadeSkipLimits && sizeMetric <= ctx.pCascadeSkipLimits[k]) continue;
        const ShadowCascadePlanes& planes = set.pCascadePlanes[k < set.planesCount ? k : 0u];
        if (TestSphereAgainstCascade(planes, sphere)) bits |= bit;
    }
    StoreCascadeBits(rec, bits);
}

void CalcCascadeMaskBox(f32 sizeMetric, ViewCullRecord& rec, const ShadowCullContext& ctx, const f32 box[6]) {
    if ((rec.flags & CullRecordFlag::kCascadeTest) == 0) return;
    const u32 bits = TestCascadeBox(ctx, sizeMetric, rec.pView->viewIndex, box, rec.pModelParams->cullBits);
    StoreCascadeBits(rec, bits);
}

void CalcCascadeMaskInstance(f32 sizeMetric, ViewCullRecord& rec, const ShadowCullContext& ctx, const f32 sphere[4]) {
    if ((rec.flags & CullRecordFlag::kCascadeTest) == 0) return;
    if (!ctx.pShadows || ctx.shadowCount == 0 || sphere[3] <= 0.0f) {
        StoreCascadeBits(rec, 0u);
        return;
    }
    const u32 view = rec.pView->viewIndex;
    const SunShadowCullSet& set = ctx.pShadows[view < ctx.shadowCount ? view : 0u];
    u32 bits = 0;
    const u32 castMask = rec.pModelParams->cullBits;
    for (u32 k = 0; k < static_cast<u32>(set.cascadeCount); ++k) {
        const u32 bit = 1u << (k & 31u);
        if ((castMask & bit) == 0) continue;
        if (ctx.pCascadeSkipLimits && !(ctx.pCascadeSkipLimits[k] < sizeMetric)) continue;
        const ShadowCascadePlanes& planes = set.pCascadePlanes[k < set.planesCount ? k : 0u];
        if (TestSphereAgainstCascade(planes, sphere)) bits |= bit;
    }
    StoreCascadeBits(rec, bits);
}

CullViewSlot& SetupCullView(CullViewList& list,
                            const ViewSetupScene& scene,
                            const ViewSetupViewData& vd,
                            const ViewSetupRecords& vr) {
    const u32 i = list.counter++;
    const u32 slot = i < list.count ? i : 0u;
    CullViewSlot& v = list.pViews[slot];

    u32 nearBits = vr.nearDepth;
    v.viewIndex = vd.viewIndex;
    v.lodMode = scene.lodMode;
    for (s32 k = 0; k < 28; ++k) {
        v.frustums[k] = vd.cameraRecords + 0x60u + 0x480ull * static_cast<u64>(k);
        v.passFrustums[k] = vd.cameraRecords + 0x2f0u + 0x480ull * static_cast<u64>(k);
    }
    if (scene.nearOverride != 0 && scene.useAltNearDepth != 0) nearBits = vd.nearDepthAlt;

    v.nearFlagDepth = nearBits ^ 0x80000000u;
    v.viewDepthLimit = vd.viewDepth ^ 0x80000000u;
    v.cullMaskBits = scene.cullMaskBits;
    v.cameraRecords = vd.cameraRecords;
    v.cameraRecords1a8 = vd.cameraRecords + 0x1a8u;
    v.occluder = vr.occluder;

    u32 bits = 0;
    const ViewSetupSettings& s = *scene.pSettings;
    if ((scene.sceneStateFlags & 1u) != 0 && s.enableStaticShadow == 1u && (scene.staticShadowBits & 3u) != 0) {
        bits = 0x10u;
    }

    const u32 viewBit = 1u << (vd.viewIndex & 31u);
    const bool open = s.enableDynamicCull == 1u && s.enableViewCull == 1u && s.disableDynamicCull == 0u;
    if (open && (scene.activeViewMask & viewBit) != 0) bits |= 0x2fu;
    v.cullBits = bits;

    u32 f0 = 0;
    if (s.enableDynamicCull == 1u && s.enableViewCull == 1u && (s.disableDynamicCull & 1u) == 0 &&
        (scene.activeViewMask & viewBit) != 0) {
        f0 = (scene.primaryViewMask & viewBit) != 0 ? 1u : 0u;
    }

    u32 f = (v.flags & 0xfeu) | f0;
    f = (f & ~4u) | (((static_cast<u32>(static_cast<u8>(vd.flags)) >> 7) & 1u) << 2);
    if (scene.shadowResourceHandle != 0 && scene.enableShadowFlag == 1u) f |= 2u;
    else f &= ~2u;

    const s32 pass5Active = v.passes[5].activeCount;
    if (scene.enablePass5Flag == 1u && (vd.flags & 0x10u) != 0 && pass5Active >= 1 && (vd.flags & 0x800u) != 0) {
        f |= 8u;
    } else {
        f &= ~8u;
    }
    v.flags = static_cast<u8>(f);

    for (CullViewPassRecord& r : v.passes) {
        r.drawCount = 0;
        r.batchCount = 0;
        r.sortKeyMask = 0xffffffffull;
        r.entryList = 0;
    }
    return v;
}

void ChooseInstanceLod(InstanceViewRecord& rec, const LodQuery& query, const LodRuleConfig& cfg) {
    rec.occluderBits = static_cast<u8>(query.occluderBits);
    u32 lod8 = rec.lod;
    if ((rec.flags & CullRecordFlag::kKeepLod) == 0) {
        const s32 floorLod = query.minLod;
        s32 lod = floorLod;
        if (rec.pLodSource != nullptr && rec.pLodSource != &rec.lod) {
            const s32 forced = static_cast<s32>(*rec.pLodSource);
            const s32 maxLod = query.lodCount - 1;
            lod = forced < maxLod ? forced : maxLod;
        } else if (query.pOwner == nullptr) {
            if (cfg.ownerlessDistanceRule) {
                const f32 dist = query.pLodTable ? query.pLodTable->distance : 0.0f;
                const f32 stepScale = query.pLodTable ? query.pLodTable->stepScale : 0.0f;
                const f32 a = rec.viewDepth + dist;
                if (a < query.viewDepthLimit && query.lodCount >= 2) {
                    const f32 f = (query.viewDepthLimit - a) * stepScale;
                    if (f <= 1.0f) {
                        lod = TruncateFloatToS32(static_cast<f64>(f) * static_cast<f64>(query.lodCount - 2) + 1.0);
                    } else {
                        lod = query.lodCount - 1;
                    }
                }
            } else if (query.pLodTable) {
                for (s32 k = query.lodCount; k > 0; --k) {
                    const s32 idx = k - 1;
                    if (rec.screenSize < query.pLodTable->sizeThresholds[k < 8 ? k : 0]) {
                        lod = idx + 1;
                        break;
                    }
                }
            }
        } else {
            lod = EvalSceneLodRule(rec, query, cfg);
        }
        if (lod < floorLod) lod = floorLod;
        rec.lod = static_cast<u8>(lod);
        lod8 = static_cast<u32>(lod) & 0xffu;
    }

    if (query.pLodTable && lod8 >= query.pLodTable->cascadeCut) {
        rec.visibilityMask &= ~CullViewMask::kCascades;
    }
}

bool CullInstancesView(const InstanceCullModel& model,
                       InstanceCullContext& ctx,
                       u32 flags,
                       u32 frameParity,
                       const LodRuleConfig& lodCfg) {
    const CullView* pV = ctx.pView;
    const u32 view = pV->viewIndex;
    const sead::Frustum& cam = *pV->ppCameras[model.pParams->cameraIndex];
    const GridOccluder* pOcc = (flags & CullFlag::kOccluder) != 0 ? pV->pOccluder : nullptr;

    InstanceSet* pSet = model.pInstanceSet;
    VisibleList& list = pSet->pVisibleLists[pSet->viewCount > view ? view : 0u];
    list.count = 0;
    list.pEntries = ctx.pArenaCursor;

    const s32 lodCount = (flags & CullFlag::kLodCount) != 0 ? static_cast<s32>(model.lodCount) : 1;
    const LodTable* pLodTable = model.pLodTables ? &model.pLodTables[view] : nullptr;

    u32 visible = 0;
    const u32 count = pSet->instanceCount;
    const u32 viewBit = 1u << (view & 31u);

    for (u32 k = 0; k < count; ++k) {
        CullInstance& inst = *pSet->ppInstances[k];
        if ((inst.flags & CullInstanceFlag::kHasRecords) == 0) continue;

        InstanceViewRecord& rec = inst.pViewRecords[view];
        rec.visibilityMask = 0;
        if ((inst.flags & CullInstanceFlag::kDraw) == 0) continue;
        if ((inst.viewMask & viewBit) == 0) continue;

        ctx.mask = ctx.fullMask;
        const f32* sp = inst.pWorldSphere;
        const f32 z = cam.view.m[2][0] * sp[0] + cam.view.m[2][1] * sp[1] + cam.view.m[2][2] * sp[2] + cam.view.m[2][3];
        rec.viewDepth = z;
        const f32 ps = (z >= 0.0f || std::isnan(z)) ? 3.4028235e38f : -(cam.invTanHalfFovy * sp[3]) / z;
        rec.screenSize = ps;

        const f32 zr = z + sp[3];
        ctx.maxDepth = ctx.maxDepth > zr ? ctx.maxDepth : zr;
        ctx.maxScreenSize = ctx.maxScreenSize > ps ? ctx.maxScreenSize : ps;

        u32 occBits = 0;
        bool culled = false;
        const f32 r = sp[3];
        if (pOcc) {
            const f32 d = r - z;
            if (cam.nearZ > d || std::isnan(cam.nearZ) || std::isnan(d)) {
                culled = true;
            } else {
                const f32 vx = cam.view.m[0][0] * sp[0] + cam.view.m[0][1] * sp[1] + cam.view.m[0][2] * sp[2] +
                               cam.view.m[0][3];
                const f32 vy = cam.view.m[1][0] * sp[0] + cam.view.m[1][1] * sp[1] + cam.view.m[1][2] * sp[2] +
                               cam.view.m[1][3];
                if (!(SidePlanesMax(cam, vx, vy, z) < r)) {
                    culled = true;
                } else {
                    const f32 nearest = -z - r;
                    if (nearest < pOcc->minDepth) {
                        culled = false;
                    } else {
                        const sead::Sphere3f viewSphere{{vx, vy, z}, r};
                        const u32 t = TestOccluderSphere(*pOcc, viewSphere, nearest);
                        if ((t & CullOccluderResult::kNotProvenVisible) == 0) {
                            culled = false;
                        } else if ((t & CullOccluderResult::kCellBits) != 0) {
                            occBits |= (t & CullOccluderResult::kCellBits);
                            culled = false;
                        } else {
                            culled = true;
                        }
                    }
                }
            }
        } else {
            if (cam.nearZ - r > -z) {
                culled = true;
            } else {
                const f32 vx = cam.view.m[0][0] * sp[0] + cam.view.m[0][1] * sp[1] + cam.view.m[0][2] * sp[2] +
                               cam.view.m[0][3];
                const f32 vy = cam.view.m[1][0] * sp[0] + cam.view.m[1][1] * sp[1] + cam.view.m[1][2] * sp[2] +
                               cam.view.m[1][3];
                culled = !(SidePlanesMax(cam, vx, vy, z) < r);
            }
        }

        u32 mask = ctx.mask;
        if (culled) {
            const u8 camIdx = ctx.pModelParams->cameraIndex;
            const u32 keep = camIdx == 0 ? 0xfffffffcu : ~(1u << (camIdx & 31u));
            mask &= keep;
            ctx.mask = mask;
        }
        if (mask == 0) continue;

        rec.visibilityMask = mask;
        LodQuery q{};
        q.pOwner = model.pLodOwner;
        q.pModelLod = model.pModelLod;
        q.pLodTable = pLodTable;
        q.lodCount = lodCount;
        q.minLod = ctx.minLod;
        q.viewDepthLimit = pV->viewDepthLimit;
        q.sphere[0] = sp[0];
        q.sphere[1] = sp[1];
        q.sphere[2] = sp[2];
        q.sphere[3] = sp[3];
        q.occluderBits = occBits;
        q.resourceReady = inst.resourceReady;
        ChooseInstanceLod(rec, q, lodCfg);
        StoreInstanceLodNibble(inst, rec.lod, view, frameParity);

        const u32 m3 = rec.visibilityMask;
        if (m3 == 0) continue;
        visible |= m3;
        AddVisibleListEntry(list, inst, static_cast<s32>(view), m3, rec.lod);
        if ((inst.flags & CullInstanceFlag::kContext) != 0) ctx.flags |= 1u;
    }

    ctx.mask = visible;
    return visible != 0;
}

}  // namespace gsys
