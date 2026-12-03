#include "gsys/gsys_VfxCallback.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

constexpr f32 kUnitLengthEpsilon = 9.094947e-14f;
constexpr f32 kInfinityRescale = 1.25e-20f;

}  // namespace

void ApplyVfxBlendOverride(nn::vfx::Renderer* pRenderer,
                           u64 passBit,
                           const nn::vfx::CallbackDrawArgs& args,
                           nn::gfx::CommandBuffer* pCmd,
                           const nn::gfx::BlendState* const blendStates[5]) {
    const nn::vfx::CameraBlock* pCb = args.pCamera;
    if ((passBit & VfxBlendPassMask) == 0) {
        if (!(passBit & VfxBlendPassGrouped)) return;
        const auto* pGs = static_cast<const VfxGroupSet*>(pCb->pGroups);
        if (!pGs || pGs->pCullScene == nullptr) return;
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
                       const GridOccluder* pOccluder) {
    if (!pEmitterSet || !pInfo) return false;
    const nn::vfx::CameraBlock* pCb = pInfo->pCamera;
    if (!pCb) return true;
    const u32 k = pCb->method - 4u;
    if (k <= 0x15u && ((0x201003u >> k) & 1u)) return true;

    const auto* pGs = static_cast<const VfxGroupSet*>(pCb->pGroups);
    const VfxCullView* pView = pGs->pCullView;
    if (!pView) return true;

    const u8* pCullState = pEmitterSet->GetCullState();
    if (pCullState && (pCullState[0xb] & 4u)) return true;
    if (!pEmitterSet->IsViewCullEnabled()) return true;
    if (globals.pGsys->cullFlags & 4u) return true;

    const f32* pCullRadius = pEmitterSet->GetCullRadius();
    f32 rad = 0.0f;
    if (pCullRadius && *pCullRadius != 0.0f) {
        rad = *pCullRadius;
    } else {
        rad = globals.pDefaults->defaultCullRadius;
    }

    const f32* scale = pEmitterSet->GetScale();
    // The largest scale component.
    const f32 s = scale[0] > scale[1] ? std::max(scale[2], scale[0]) : std::max(scale[2], scale[1]);

    f32 c[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const f32* pCullCentre = pEmitterSet->GetCullCentre();
    if (pCullCentre) nn::util::CopyMemory(c, pCullCentre, 12);

    const f32 r = s * rad;
    f32 cs[3];
    for (s32 i = 0; i < 3; ++i) cs[i] = c[i] * s;

    const f32 (*world)[4] = pEmitterSet->GetWorldMatrix();
    f32 p[3];
    for (s32 i = 0; i < 3; ++i) {
        p[i] = world[0][i] * cs[0] + world[1][i] * cs[1] + world[2][i] * cs[2] + world[3][i];
    }

    if (pCb->cullPlaneSetIndex != -1) {
        if (r <= 0.0f) return false;
        const VfxCullScene* pM = pGs->pCullScene;
        const u32 vi = pCb->viewIndex < pM->recordCount ? pCb->viewIndex : 0u;
        const VfxCullRecord* pRec = &pM->pRecords[vi];
        const u32 set = static_cast<u32>(pCb->cullPlaneSetIndex);
        const VfxCullPlanes* pPl = &pRec->pSubs[set < pRec->subCount ? set : 0u];
        for (s32 i = 0; i < pPl->count; ++i) {
            const f32* q = pPl->planes[i < 24 ? i : 0];
            const f32 d = q[0] * p[0] + q[1] * p[1] + q[2] * p[2] - q[3];
            if (r < d) return false;
        }
    }

    if (const auto* pCam = static_cast<const VfxCullCamera*>(pCb->pCameraExtra)) {
        f32 q[4];
        for (s32 i = 0; i < 4; ++i) {
            q[i] = pCam->view[0][i] * p[0] + pCam->view[1][i] * p[1] + pCam->view[2][i] * p[2] + pCam->view[3][i];
        }
        const f32 nz = -q[2];
        if ((pCam->nearZ - r) > nz) return false;
        if (pCam->farZ < (nz - r)) return false;
        for (s32 j = 0; j < 4; ++j) {
            const f32 d = pCam->planes[j][0] * q[0] + pCam->planes[j][1] * q[1] + pCam->planes[j][2] * q[2] -
                          pCam->planes[j][3];
            if (!(d < r)) return false;
        }
    }

    if (!pEmitterSet->IsOccluderCullEnabled()) return true;
    if (!pOccluder) return true;
    const f32 (*vr)[4] = pView->occluder.current.view.m;
    const f32 z = vr[2][0] * p[0] + vr[2][1] * p[1] + vr[2][2] * p[2] + vr[2][3];
    const f32 nearest = -(z + r);
    if (pOccluder->minDepth > nearest) return true;
    const f32 x = vr[0][0] * p[0] + vr[0][1] * p[1] + vr[0][2] * p[2] + vr[0][3];
    const f32 y = vr[1][0] * p[0] + vr[1][1] * p[1] + vr[1][2] * p[2] + vr[1][3];
    const sead::Sphere3f viewSphere{{x, y, z}, r};
    const u32 t = TestOccluderSphere(*pOccluder, viewSphere, nearest);
    return t != 1u;
}

bool CheckVfxRendererDraw(const nn::vfx::Renderer* pRenderer,
                          const nn::vfx::RenderInfo& info) {
    const nn::vfx::RendererResource* pRes = pRenderer->GetResource();
    return CheckVfxRendererDraw(pRenderer, info, pRes ? pRes->GetResourceType() : 0u);
}

bool CheckVfxRendererDraw(const nn::vfx::Renderer* pRenderer, const nn::vfx::RenderInfo& info, u32 resType) {
    if (resType <= 0x19u && ((1u << resType) & 0x02010010u) != 0) {
        if (info.pEmitterSet->GetValue360() != 0) return false;
    }

    if (!pRenderer->TestFlag(0)) return true;

    const nn::vfx::CameraBlock* pCam = info.pCamera;
    const s32 drawPass = pRenderer->GetDrawPass();
    const u32 variation = pCam->variation;

    if (resType <= 0x1cu && ((1u << resType) & 0x14200000u) != 0) {
        if (variation != 1u && pRenderer->TestFlag(1)) return false;
    } else if (static_cast<u32>(drawPass) <= 0x16u &&
               ((0x400082u >> drawPass) & 1u) != 0 && variation == 1u) {
        return false;
    }

    if (drawPass == 5 && pCam->variation == 1u && pRenderer->TestFlag(2)) {
        return false;
    }
    return true;
}

void SwitchVfxRendererPass(const nn::vfx::Renderer* pRenderer,
                           nn::vfx::RenderInfo& info,
                           const VfxGsysGlobals& globals,
                           f32 afterDofAutoSwitchDist) {
    if (pRenderer->GetDrawPass() != 7) return;
    if (pRenderer->TestFlag(3)) return;
    const VfxGsysState* pGs = globals.pGsys;
    const u32 idx = 1u - pGs->dofRecordIndex;
    const VfxDofSwitchRecord& rec = pGs->dofRecords[idx < 2u ? idx : 0u];
    if (rec.enabled != 1u) return;

    const auto* pEm = reinterpret_cast<const VfxEmitterTranslation*>(info.pEmitter);
    f32 t[3];
    for (s32 k = 0; k < 3; ++k) t[k] = pEm->scale[k] * pEm->pDir[k] + pEm->pBase[k];

    const f32 (*world)[4] = info.pEmitterSet->GetWorldMatrix();
    f32 pos[3];
    for (s32 k = 0; k < 3; ++k) {
        pos[k] = t[0] * world[0][k] + t[1] * world[1][k] + t[2] * world[2][k] + world[3][k];
    }

    const f32 ex = pGs->cameraEye[0];
    const f32 ey = pGs->cameraEye[1];
    const f32 ez = pGs->cameraEye[2];
    f32 dx = pGs->cameraLook[0] - ex;
    f32 dy = pGs->cameraLook[1] - ey;
    f32 dz = pGs->cameraLook[2] - ez;
    f32 len = nn::util::Sqrt(dx * dx + dy * dy + dz * dz);
    if (len <= kUnitLengthEpsilon) {
        dx = 0.0f;
        dy = 0.0f;
        dz = 0.0f;
    } else {
        if (len == std::numeric_limits<f32>::infinity()) {
            dx *= kInfinityRescale;
            dy *= kInfinityRescale;
            dz *= kInfinityRescale;
            len = nn::util::Sqrt(dx * dx + dy * dy + dz * dz);
        }
        const f32 inv = 1.0f / len;
        dx *= inv;
        dy *= inv;
        dz *= inv;
    }

    const f32 px = pos[0] - ex;
    const f32 py = pos[1] - ey;
    const f32 pz = pos[2] - ez;
    const f32 dist = dx * px + dy * py + dz * pz;
    info.rendererPass = dist >= rec.nearDistance + afterDofAutoSwitchDist ? 6 : 7;
}

}  // namespace gsys
