#include "gsys/gsys_Cull.h"

namespace gsys {

namespace {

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

/// ViewSetupViewData::flags (meanings unknown beyond their use)
namespace ViewDataFlag {
constexpr s32 kViewFlagBit2SourceBit = 7;   // into ModelViewFlag::kViewDataBit7Bit
constexpr u16 kPass5A = 0x10;               // with kPass5B: ModelViewFlag::kRecordFlag5Bit
constexpr u16 kPass5B = 0x800;
}  // namespace ViewDataFlag

constexpr u32 SetBit(u32 value, s32 bit, bool on) {
    return on ? (value | (1u << bit)) : (value & ~(1u << bit));
}

}  // namespace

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

ModelView& SetupCullView(CullViewList& list, const ViewSetupScene& scene, const ViewSetupViewData& vd,
                         const ViewSetupRecords& vr) {
    const u32 i = list.counter++;
    const u32 slot = i < list.count ? i : 0u;
    ModelView& v = list.pViews[slot];

    f32 nearDepth = vr.nearDepth;
    v.viewIndex = vd.viewIndex;
    v.unk03 = scene.lodMode;
    for (s32 k = 0; k < ViewCameraCount; ++k) {
        v.ppCameras[k] = &vd.pCameraRecords[k].camera;
        v.ppCullVolumes[k] = &vd.pCameraRecords[k].camera.cullVolume;
    }
    if (scene.pNearOverride != nullptr && scene.useAltNearDepth != 0) nearDepth = vd.nearDepthAlt;

    v.nearFlagDepth = -nearDepth;
    v.viewDepthLimit = -vd.viewDepth;
    v.cullMaskBits = scene.cullMaskBits;
    v.pCameraRecords = vd.pCameraRecords;
    v.pMainProjection = &vd.pCameraRecords[0].camera.projection.m[0][0];
    v.pOccluder = vr.pOccluder;

    u32 bits = 0;
    const ViewSetupSettings& s = *scene.pSettings;
    if ((scene.sceneStateFlags & 1u) != 0 && s.enableStaticShadow == 1u && (scene.staticShadowBits & 3u) != 0) {
        bits = 1u << ModelViewCullBit::kMaskBit9Bit;
    }

    const u32 viewBit = 1u << (vd.viewIndex & 31u);
    const bool open = s.enableDynamicCull == 1u && s.enableViewCull == 1u && s.disableDynamicCull == 0u;
    if (open && (scene.activeViewMask & viewBit) != 0) bits |= (1u << ModelViewCullBit::kCascadesBit) | kModelCascadeBits;
    v.cullBits = bits;

    u32 primary = 0;
    if (s.enableDynamicCull == 1u && s.enableViewCull == 1u && (s.disableDynamicCull & 1u) == 0 &&
        (scene.activeViewMask & viewBit) != 0) {
        primary = (scene.primaryViewMask & viewBit) != 0 ? 1u : 0u;
    }

    u32 f = v.flags;
    f = SetBit(f, ModelViewFlag::kCascadeIndexBit, primary != 0);
    f = SetBit(f, ModelViewFlag::kViewDataBit7Bit, ((vd.flags >> ViewDataFlag::kViewFlagBit2SourceBit) & 1u) != 0);
    f = SetBit(f, ModelViewFlag::kSecondCameraBit, scene.pShadowResource != nullptr && scene.enableShadowFlag == 1u);
    const bool pass5 = scene.enablePass5Flag == 1u && (vd.flags & ViewDataFlag::kPass5A) != 0 &&
                       v.passes[5].activeCount >= 1 && (vd.flags & ViewDataFlag::kPass5B) != 0;
    f = SetBit(f, ModelViewFlag::kRecordFlag5Bit, pass5);
    v.flags = static_cast<u8>(f);

    for (CullViewPassRecord& r : v.passes) {
        r.drawCount = 0;
        r.batchCount = 0;
        r.sortKeyMask = 0xffffffffull;
        r.pEntries = nullptr;
    }
    return v;
}

}  // namespace gsys
