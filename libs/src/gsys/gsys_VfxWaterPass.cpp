// The water pass's effect draws: the per-view draw of one (method, view kind) with the camera rows the caller gives,
// the method pairs 0x14 / 0x15 and 0x11 / 0x12, the water depth pass (methods 0xc / 0xd, kind 3) and the pass key
// entry. The engine keeps DrawVfxViewKindMethod in the gsys effect draw unit with DrawMethodDispatch
// (gsys_VfxDraw.cpp); it lives here so that the water pass can be checked with the dispatch as a stub.
#include <cstdio>

#include "agl/agl_GpuEvent.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

namespace gsys {
namespace {

constexpr u32 kWaterSurfaceBits = 0x1f;

void DrawVfxMethodPair(const VfxViewSetHolder& holder, VfxGfxContext* pGfx, VfxDrawView& view, bool drawView,
                       u32 methodA, u32 methodB, VfxViewKind kind, VfxManager* pMgr,
                       const agl::PrimitiveTextures& prims) {
    if (pMgr && nn::util::HasAny(pMgr->flags, VfxManagerFlag::NoViewMethods)) return;
    if (!drawView) {
        VfxManager::DrawSceneMethod(view, pGfx, *holder.pViews, methodA, 0, nullptr, VfxViewKind::None, pMgr, pMgr);
        VfxManager::DrawSceneMethod(view, pGfx, *holder.pViews, methodB, 0, nullptr, VfxViewKind::None, pMgr, pMgr);
        return;
    }
    if (pMgr) SetVfxColorWritesEnabled(false, pGfx);
    DrawVfxViewKindMethod(view, pGfx, methodA, kind, view.pCameras->viewMatrix.m, view.pCameras->frustum.projection.m,
                          reinterpret_cast<const VfxCullCamera*>(&view.pCameras->frustum), -1, pMgr, prims);
    DrawVfxViewKindMethod(view, pGfx, methodB, kind, view.pCameras->viewMatrix.m, view.pCameras->frustum.projection.m,
                          reinterpret_cast<const VfxCullCamera*>(&view.pCameras->frustum), -1, pMgr, prims);
    if (pMgr) SetVfxColorWritesEnabled(true, pGfx);
}

}  // namespace

void VfxWaterDrawer::CheckCallbacks() const {
    const auto check = [](const char* pSlot, engine::GuestCode code, const void* pKnown) {
        const u64 address = static_cast<u64>(code);
        if (address == 0 || address == reinterpret_cast<u64>(pKnown)) return;
        char text[96];
        std::snprintf(text, sizeof(text), "gsys: the effects' function %s is 0x%llx, which libs does not have", pSlot,
                      static_cast<unsigned long long>(address));
        engine::Fatal(text);   // DEVIATION(vfx-water-callbacks)
    };
    check("before kind 3", beforeKind3, nullptr);
    check("after kind 3", afterKind3, nullptr);
    check("before kind 4", beforeKind4, engine::addresses.pVfxNoCallback);
    check("before the water", preDraw, engine::addresses.pWaterEffectsWait);
    check("before a shadow", beforeShadow, nullptr);
}

void SetVfxColorWritesEnabled(bool enabled, VfxGfxContext* pGfx) {
    if (!pGfx) return;
    SetVfxColorWriteMask(&pGfx->commandBuffer, enabled ? 0xfu : 0u);
}

void DrawVfxViewKindMethod(const VfxDrawView& view, VfxGfxContext* pGfx, u32 method, VfxViewKind kind, const f32 viewRows[3][4],
                           const f32 projection[4][4], const VfxCullCamera* pCamera, s32 cullPlaneSetIndex) {
    DrawVfxViewKindMethod(view, pGfx, method, kind, viewRows, projection, pCamera, cullPlaneSetIndex,
                          s_pVfxManager, *agl::s_pPrimitiveTextures);
}

void DrawVfxViewKindMethod(const VfxDrawView& view, VfxGfxContext* pGfx, u32 method, VfxViewKind kind,
                           const f32 viewRows[3][4], const f32 projection[4][4], const VfxCullCamera* pCamera,
                           s32 cullPlaneSetIndex, VfxManager* pMgr, const agl::PrimitiveTextures& prims) {
    if (!view.IsVfxEnabled() || !pMgr) return;
    const u32 mask = 1u << (method & 31u);
    if ((pMgr->methodEnable & mask) == 0) return;
    if (!ViewHasEmitters(*pMgr, *view.pShadowHolder, mask)) return;

    const s32 core = static_cast<s32>(engine::WorkerIndex());
    pMgr->pSystem->SetCoreSlot(core, nn::gfx::DescriptorSlot(static_cast<u64>(prims.Get(agl::PrimitiveTexture::White2D)->textureId)));
    pMgr->pSystem->SetCoreTexture(core, nn::gfx::DescriptorSlot(static_cast<u64>(prims.Get(agl::PrimitiveTexture::Depth32_1)->textureId)));

    if ((pMgr->methodEnable & mask) == 0) return;
    const VfxGroupSet* pGroups = view.pShadowHolder;
    if (!ViewHasEmitters(*pMgr, *pGroups, mask)) return;

    nn::vfx::CameraBlock cb{};
    cb.nearPlane = 0.1f;
    cb.farPlane = 1.0f;
    cb.aspect = 1.0f;
    cb.fovy = 1.0f;
    cb.tanHalfFovy = 1.0f;
    cb.offsetX = 0.0f;
    cb.offsetY = 0.0f;
    cb.method = VfxDrawMethod_None;
    cb.viewIndex = view.viewSlot;
    cb.targetD0 = -1;
    cb.targetD4 = -1;
    cb.pGroups = pGroups;
    switch (kind) {
    case VfxViewKind::Methods14And15:
    case VfxViewKind::Methods11And12:
    case VfxViewKind::WaterDepth:
        cb.viewKind = static_cast<s32>(kind);
        cb.method = method;
        cb.variation = pMgr->waterVariation;
        break;
    case VfxViewKind::Kind4:
        cb.viewKind = static_cast<s32>(kind);
        cb.method = method;
        cb.variation = pMgr->kind4Variation;
        break;
    case VfxViewKind::None:
        break;
    }

    for (s32 row = 0; row < 3; ++row) {
        for (s32 col = 0; col < 4; ++col) cb.view[row][col] = viewRows[row][col];
    }
    for (s32 row = 0; row < 4; ++row) {
        for (s32 col = 0; col < 4; ++col) cb.projection[row][col] = projection[row][col];
    }
    cb.pCameraExtra = pCamera;
    cb.cullPlaneSetIndex = cullPlaneSetIndex;
    for (s32 i = 0; i < 3; ++i) {
        cb.eye[i] = nn::util::math::fma(-cb.view[2][i], cb.view[2][3], nn::util::math::fma(-cb.view[0][i], cb.view[0][3], -cb.view[1][3] * cb.view[1][i]));
    }

    const agl::DynamicTextureShape& depth = prims.Get(agl::PrimitiveTexture::Depth32_1)->shape;
    cb.width = static_cast<f32>(nn::util::Max<u32>(depth.width, 1u));
    cb.height = static_cast<f32>(depth.type == 3 ? depth.height : nn::util::Max<u32>(depth.height, 1u));
    if (pCamera) {
        cb.nearPlane = pCamera->nearZ;
        cb.farPlane = pCamera->farZ;
        cb.aspect = pCamera->value8c;
        cb.fovy = pCamera->value90;
        cb.tanHalfFovy = pCamera->value94;
        cb.offsetX = pCamera->value98;
        cb.offsetY = pCamera->value9c;
    }
    cb.pGfxContext = pGfx;
    const bool includeLastGroup = (view.vfxFlags & RmViewRecord::Flag_IncludeLastGroup) != 0;
    pMgr->DrawMethodDispatch(pGfx, pGroups->vfxGroups, pGroups->vfxGroupCount, mask, cb, includeLastGroup);
}

void DrawVfxMethods14And15(const VfxViewSetHolder& holder, VfxGfxContext* pGfx, VfxDrawView& view, bool drawView,
                           VfxManager* pMgr, const agl::PrimitiveTextures& prims) {
    DrawVfxMethodPair(holder, pGfx, view, drawView, VfxDrawMethod_20, VfxDrawMethod_FogPrePassHalf, VfxViewKind::Methods14And15, pMgr, prims);
}

void DrawVfxMethods11And12(const VfxViewSetHolder& holder, VfxGfxContext* pGfx, VfxDrawView& view, bool drawView,
                           VfxManager* pMgr, const agl::PrimitiveTextures& prims) {
    DrawVfxMethodPair(holder, pGfx, view, drawView, VfxDrawMethod_17, VfxDrawMethod_18, VfxViewKind::Methods11And12, pMgr, prims);
}

// job_sync_water_wait
void WaitForEffectLists(agl::DrawHolder& holder) {
    auto& scene = *reinterpret_cast<ColorCopyPass*>(s_pEnvPlayer->pScene);
    scene.vfxEvent.Wait(holder);
}

void DrawVfxWaterPass(const VfxWaterDrawer& drawer, VfxGfxContext* pGfx, const VfxViewSet& views, VfxDrawView& view,
                      u32 index, VfxPassContext* pPassCtx, VfxManager* pMgr, const agl::PrimitiveTextures& prims) {
    drawer.CheckCallbacks();
    if (drawer.preDraw != engine::GuestCode{}) WaitForEffectLists(*reinterpret_cast<agl::DrawHolder*>(pGfx));

    const VfxWaterObject* pWater = views.GetRecord(index).pWater;
    const u32 surfaces = (pWater->surfaceMaskA | pWater->surfaceMaskB) & kWaterSurfaceBits;
    if (surfaces != 0 && !pMgr) return;   // the engine faults here (it reads the manager's flags)
    const bool drawPairs = surfaces == 0 || nn::util::HasAny(pMgr->flags, VfxManagerFlag::WaterEffectsAlways);
    if (drawPairs) {
        const VfxViewSetHolder& holder = drawer.pScene->viewSetHolder;
        DrawVfxMethods14And15(holder, pGfx, view, true, pMgr, prims);
        DrawVfxMethods11And12(holder, pGfx, view, true, pMgr, prims);
    }

    const bool colorWritesOff = drawPairs ? (pMgr && pGfx) : pGfx != nullptr;
    if (colorWritesOff) SetVfxColorWritesEnabled(false, pGfx);
    DrawVfxViewKindMethod(view, pGfx, VfxDrawMethod_SceneOpaque, VfxViewKind::WaterDepth, view.pCameras->viewMatrix.m, view.pCameras->frustum.projection.m,
                          reinterpret_cast<const VfxCullCamera*>(&view.pCameras->frustum), -1, pMgr, prims);
    DrawVfxViewKindMethod(view, pGfx, VfxDrawMethod_SceneMask, VfxViewKind::WaterDepth, view.pCameras->viewMatrix.m, view.pCameras->frustum.projection.m,
                          reinterpret_cast<const VfxCullCamera*>(&view.pCameras->frustum), -1, pMgr, prims);
    if (pGfx && pMgr) SetVfxColorWriteMask(&pGfx->commandBuffer, 0xf);
}

void DrawVfxWaterPassEntry(const VfxWaterDrawer& drawer, VfxGfxContext* pGfx, const VfxViewSet& views,
                           VfxDrawView& view, u32 index, VfxPassContext& passCtx, const VfxManager& gateMgr,
                           VfxManager* pMgr, const agl::PrimitiveTextures& prims) {
    if (passCtx.passKey == 1) {
        VfxManager::DrawSceneMethod(view, pGfx, views, VfxDrawMethod_SceneOpaque, 0, &passCtx, VfxViewKind::None, &gateMgr, pMgr);
        VfxManager::DrawSceneMethod(view, pGfx, views, VfxDrawMethod_SceneMask, 0, &passCtx, VfxViewKind::None, &gateMgr, pMgr);
        const bool methods14And15 = nn::util::HasAny(gateMgr.flags, VfxManagerFlag::ViewMethods14And15) && !nn::util::HasAny(gateMgr.flags, VfxManagerFlag::NoViewMethods);
        if (!methods14And15) return;
        VfxManager::DrawSceneMethod(view, pGfx, views, VfxDrawMethod_20, 0, &passCtx, VfxViewKind::None, &gateMgr, pMgr);
        VfxManager::DrawSceneMethod(view, pGfx, views, VfxDrawMethod_FogPrePassHalf, 0, &passCtx, VfxViewKind::None, &gateMgr, pMgr);
        return;
    }
    if (passCtx.passKey == 2 || passCtx.passKey == 3) {
        DrawVfxWaterPass(drawer, pGfx, views, view, index, &passCtx, pMgr, prims);
    }
}

}  // namespace gsys
