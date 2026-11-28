#include "gsys/gsys_VfxCallback.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

inline u32 FloatToBits(f32 v) { return __builtin_bit_cast(u32, v); }
inline f32 BitsToFloat(u32 u) { return __builtin_bit_cast(f32, u); }
inline bool IsNaN(f32 v) { return (FloatToBits(v) & 0x7fffffffu) > 0x7f800000u; }

template <typename T>
inline T LoadAt(const void* pBase, usize off) {
    T v{};
    nn::util::CopyMemory(&v, static_cast<const u8*>(pBase) + off, sizeof(T));
    return v;
}

inline f32 MaxPropagateNaN(f32 a, f32 b) {
    const bool na = IsNaN(a);
    const bool nb = IsNaN(b);
    if (na || nb) return na ? a : b;
    if (a == 0.0f && b == 0.0f) {
        return ((FloatToBits(a) & FloatToBits(b)) & 0x80000000u) ? -0.0f : 0.0f;
    }
    return a > b ? a : b;
}

inline f32 MaxV4(const f32 v[4]) {
    return MaxPropagateNaN(MaxPropagateNaN(v[0], v[1]), MaxPropagateNaN(v[2], v[3]));
}

}  // namespace

void ApplyVfxBlendOverride(nn::vfx::Renderer* pRenderer,
                           u64 passBit,
                           const nn::vfx::CallbackDrawArgs& args,
                           nn::gfx::CommandBuffer* pCmd,
                           const nn::gfx::BlendState* const blendStates[5]) {
    const nn::vfx::CameraBlock* pCb = args.pCamera;
    if ((passBit & VfxBlendPassMask) == 0) {
        if (!(passBit & VfxBlendPassGrouped)) return;
        if (LoadAt<u64>(pCb->pGroups, 0) == 0) return;
    }
    const bool flag5 = pRenderer->TestFlag(5);
    const bool flag6 = pRenderer->TestFlag(6);
    const u64 index = flag6 ? 4ull : static_cast<u64>(flag5 ? 1u : 0u);
    const nn::gfx::BlendState* pState = blendStates ? blendStates[index] : nullptr;
    if (pCmd && pState) {
        pCmd->SetBlendState(pState);
    }
}

bool CullVfxEmitterSet(const nn::vfx::EmitterSet* pEmitterSet,
                       const nn::vfx::EmitterSetInfo* pInfo,
                       const VfxGsysGlobals& globals,
                       const sead::Occluder* pOccluder) {
    if (!pEmitterSet || !pInfo) return false;
    const nn::vfx::CameraBlock* pCb = pInfo->pCamera;
    if (!pCb) return true;
    const u32 k = pCb->method - 4u;
    if (k <= 0x15u && ((0x201003u >> k) & 1u)) return true;

    const auto* pGs = static_cast<const VfxGroupSet*>(pCb->pGroups);
    const VfxCullView* pView = pGs->pCullView;
    if (!pView) return true;

    const u8* pCullState = LoadAt<const u8*>(pEmitterSet, 0x380);
    if (pCullState && (pCullState[0xb] & 4u)) return true;
    if (LoadAt<u8>(pEmitterSet, 0xb4) != 1u) return true;
    if (globals.pGsys[0x300] & 4u) return true;

    const f32* pCullRadius = LoadAt<const f32*>(pEmitterSet, 0x108);
    f32 rad = 0.0f;
    if (pCullRadius && *pCullRadius != 0.0f) {
        rad = *pCullRadius;
    } else {
        rad = LoadAt<f32>(globals.pDefaults, 0x13c);
    }

    f32 scale[3] = {};
    nn::util::CopyMemory(scale, reinterpret_cast<const u8*>(pEmitterSet) + 0x300, sizeof(scale));
    const f32 sx = scale[0], sy = scale[1], sz = scale[2];
    const f32 s4 = sx > sz ? sx : sz;
    const f32 s3 = sy > sz ? sy : sz;
    const f32 s = sx > sy ? s4 : s3;

    f32 c[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const f32* pCullCentre = LoadAt<const f32*>(pEmitterSet, 0x110);
    if (pCullCentre) nn::util::CopyMemory(c, pCullCentre, 12);

    const f32 r = s * rad;
    f32 cs[3];
    for (s32 i = 0; i < 3; ++i) cs[i] = c[i] * s;

    f32 world[4][4] = {};
    nn::util::CopyMemory(world, reinterpret_cast<const u8*>(pEmitterSet) + 0x270, sizeof(world));
    f32 p[3];
    for (s32 i = 0; i < 3; ++i) {
        f32 t = world[0][i] * cs[0] + world[3][i];
        t = world[1][i] * cs[1] + t;
        p[i] = world[2][i] * cs[2] + t;
    }

    if (pCb->reservedA8 != -1) {
        if (!(r > 0.0f) && !IsNaN(r)) return false;
        const VfxCullScene* pM = pGs->pCullScene;
        const u32 vi = pCb->viewIndex < pM->recordCount ? pCb->viewIndex : 0u;
        const auto* pRec = reinterpret_cast<const VfxCullRecord*>(pM->pRecords + static_cast<s64>(static_cast<s32>(vi)) * 0x15d0);
        const u32 ai = static_cast<u32>(pCb->reservedA8) < pRec->subCount ? static_cast<u32>(pCb->reservedA8) : 0u;
        const auto* pPl = reinterpret_cast<const VfxCullPlanes*>(pRec->pSubs + static_cast<s64>(static_cast<s32>(ai)) * 0x628);
        const s32 n = pPl->count;
        if (n >= 1) {
            for (u64 i = 0;;) {
                const f32* q = pPl->planes[i < 0x18u ? i : 0u];
                f32 d = q[0] * p[0];
                d = q[1] * p[1] + d;
                d = q[2] * p[2] + d;
                d = d - q[3];
                if (r < d) return false;
                ++i;
                if (static_cast<u64>(static_cast<u32>(n)) == i) break;
            }
        }
    }

    if (const auto* pCam = static_cast<const VfxCullCamera*>(pCb->pCameraExtra)) {
        f32 q[4];
        for (s32 i = 0; i < 4; ++i) {
            f32 t = pCam->view[0][i] * p[0] + pCam->view[3][i];
            t = pCam->view[1][i] * p[1] + t;
            q[i] = pCam->view[2][i] * p[2] + t;
        }
        const f32 nz = -q[2];
        if ((pCam->nearZ - r) > nz) return false;
        if (pCam->farZ < (nz - r)) return false;
        f32 mv[4];
        for (s32 j = 0; j < 4; ++j) {
            f32 t = -pCam->planes[j][3];
            t = pCam->planes[j][1] * q[1] + t;
            t = pCam->planes[j][0] * q[0] + t;
            mv[j] = pCam->planes[j][2] * q[2] + t;
        }
        const f32 mx = MaxV4(mv);
        if (!(mx < r)) return false;
    }

    if (LoadAt<u8>(pEmitterSet, 0xb0) != 1u) return true;
    if (!pOccluder) return true;
    const f32 (*vr)[4] = pView->viewRows;
    f32 z = vr[2][0] * p[0] + vr[2][3];
    z = vr[2][1] * p[1] + z;
    z = vr[2][2] * p[2] + z;
    const f32 nearest = -(z + r);
    if (pOccluder->skipDepth > nearest) return true;
    f32 x = vr[0][0] * p[0] + vr[0][3];
    x = vr[0][1] * p[1] + x;
    x = vr[0][2] * p[2] + x;
    f32 y = vr[1][0] * p[0] + vr[1][3];
    y = vr[1][1] * p[1] + y;
    y = vr[1][2] * p[2] + y;
    const sead::Sphere3f viewSphere{{x, y, z}, r};
    const u32 t = sead::TestOccluderSphere(*pOccluder, viewSphere, nearest);
    return t != 1u;
}

void SwitchVfxRendererPass(const nn::vfx::Renderer* pRenderer,
                           nn::vfx::RenderInfo& info,
                           const VfxGsysGlobals& globals,
                           f32 afterDofAutoSwitchDist) {
    if (pRenderer->GetDrawPass() != 7) return;
    if (pRenderer->TestFlag(3)) return;
    const u8* pGs = globals.pGsys;
    u32 idx = LoadAt<u32>(pGs, 0x30c);
    idx = 1u - idx;
    const u8* pRec = pGs + 0xf2d0 + (idx < 2u ? static_cast<u64>(idx) * 12u : 0u);
    if (pRec[0] != 1u) return;

    const auto* pEm = reinterpret_cast<const VfxEmitterTranslation*>(info.pEmitter);
    f32 t[3];
    for (s32 k = 0; k < 3; ++k) t[k] = pEm->scale[k] * pEm->pDir[k] + pEm->pBase[k];

    f32 world[4][4] = {};
    nn::util::CopyMemory(world, reinterpret_cast<const u8*>(info.pEmitterSet) + 0x270, sizeof(world));
    f32 pos[3];
    for (s32 k = 0; k < 3; ++k) {
        f32 v = t[0] * world[0][k] + world[3][k];
        v = t[1] * world[1][k] + v;
        pos[k] = t[2] * world[2][k] + v;
    }

    const f32 ex = LoadAt<f32>(pGs, 0x3f0);
    const f32 ey = LoadAt<f32>(pGs, 0x3f4);
    const f32 ez = LoadAt<f32>(pGs, 0x3f8);
    f32 dx = LoadAt<f32>(pGs, 0x3fc) - ex;
    f32 dy = LoadAt<f32>(pGs, 0x400) - ey;
    f32 dz = LoadAt<f32>(pGs, 0x404) - ez;
    f32 len = nn::util::Sqrt(dz * dz + (dy * dy + dx * dx));
    if (len <= BitsToFloat(0x29cccccdu)) {
        dx = 0.0f;
        dy = 0.0f;
        dz = 0.0f;
    } else {
        if (len == BitsToFloat(0x7f800000u)) {
            const f32 k = BitsToFloat(0x1f13cd3bu);
            dx *= k;
            dy *= k;
            dz *= k;
            len = nn::util::Sqrt(dz * dz + (dy * dy + dx * dx));
        }
        const f32 inv = 1.0f / len;
        dx *= inv;
        dy *= inv;
        dz *= inv;
    }

    const f32 px = pos[0] - ex;
    const f32 py = pos[1] - ey;
    const f32 pz = pos[2] - ez;
    const f32 dist = dx * px + (dy * py + dz * pz);
    const f32 nearVal = LoadAt<f32>(pRec, 8);
    const f32 lim = nearVal + afterDofAutoSwitchDist;
    info.rendererPass = (dist < lim || IsNaN(dist) || IsNaN(lim)) ? 7 : 6;
}

}  // namespace gsys
