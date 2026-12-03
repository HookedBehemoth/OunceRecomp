#include "gsys/gsys_CubeFaceDraw.h"

#include <cmath>
#include <cstring>

#include "agl/agl_CubeMap.h"
#include "agl/agl_LocalTargets.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_BakeLightDraw.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SkyTables.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/vfx/vfx_Renderer.h"

// What the scene adds to the faces of the environment's cubes: the sky, effects and the bake lights

namespace gsys {

namespace {

enum Phase : u32 { Phase_BeforeKeys = 0, Phase_AfterKeys = 1, Phase_End = 2 };
constexpr u32 kMethod = 5;

/// What the effects' callbacks read of the pass
struct VfxPass {
    u8 unk00[0x78] = {};
    u8 unset[0x80];
    u32 unkf8 = 0;
    u32 unkfc = 0;
    const void* pUnk100 = nullptr;
};
static_assert(NN_OFFSETOF(VfxPass, unset) == 0x78);
static_assert(NN_OFFSETOF(VfxPass, pUnk100) == 0x100);

VfxManager& GetManager() { return *static_cast<VfxManager*>(scene::GetVfxManager()); }

bool HasEmitters() {
    const engine::Calls& calls = engine::GetCalls();
    const VfxManager& manager = GetManager();
    const u32 mask = 1u << kMethod;
    if ((manager.methodEnable & mask) == 0) return false;
    if ((calls.vfx_group_has_emitters(manager.pSystem, 0, mask) & 1) != 0) return true;
    const u32 lastGroup = calls.vfx_system_last_group(manager.pSystem);
    return (calls.vfx_group_has_emitters(manager.pSystem, lastGroup, mask) & 1) != 0;
}

void DrawEmitters(agl::DrawHolder& holder, agl::RenderBuffer& buffer, const agl::env::CubeViewArray& views, const agl::ViewCamera& camera) {
    const sead::Frustum& frustum = camera.frustum;
    VfxPass pass;
    std::memset(pass.unset, 0xff, sizeof pass.unset);

    nn::vfx::CameraBlock block{};
    std::memcpy(block.view, &frustum.view44, sizeof block.view);
    std::memcpy(block.projection, &frustum.projection, sizeof block.projection);
    const auto& m = block.view;
    for (s32 i = 0; i < 3; i++) block.eye[i] = std::fma(-m[2][i], m[2][3], -std::fma(m[1][3], m[1][i], m[0][i] * m[0][3]));   // (a zero's sign is the game's)
    const f32* pArea = buffer.GetPhysicalArea();
    block.width = pArea[2] - pArea[0];
    block.height = pArea[3] - pArea[1];
    block.nearPlane = frustum.nearZ;
    block.farPlane = frustum.farZ;
    block.value8c = frustum.aspect;
    block.value90 = frustum.fovy;
    block.value94 = frustum.tanHalfFovy;
    block.value98 = frustum.offset.x;
    block.value9c = frustum.offset.y;
    block.pCameraExtra = &frustum;
    block.pGfxContext = &holder;
    block.method = kMethod;
    block.variation = 1;
    block.texture = reinterpret_cast<const VfxDrawView&>(views).textureTables[0].GetCurrentTexture();
    block.targetD0 = -1;
    block.targetD4 = -1;
    block.pGroups = &pass;
    block.reservedF0 = reinterpret_cast<u64>(&views);
    const s32 group = 0;
    engine::GetCalls().draw_method_dispatch(&GetManager(), &holder, &group, 1, 1u << kMethod, &block, 1);
}

void DrawEffects(agl::DrawHolder& holder, const agl::env::CubeCaptureEvent& capture, const agl::ViewCamera& camera) {
    if (!HasEmitters()) return;
    auto& buffer = reinterpret_cast<agl::RenderBuffer&>(const_cast<agl::env::CubeRenderBuffer&>(*capture.pBuffer));
    agl::Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + agl::kVirtualTableHeader;
    viewport.bounds = agl::CalcViewportBounds(capture.pBuffer->width, capture.pBuffer->height, *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    agl::record::SetViewport(holder, viewport, buffer);
    agl::record::BeginTargets(holder, buffer, 0);
    DrawEmitters(holder, buffer, *capture.pViews, camera);
    void* pEnd = engine::GetVirtual(&buffer, scene::kRenderBufferEnd);
    if (pEnd == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pEnd, &buffer, &holder);
    }
}

}  // namespace

void ColorCopyPass::DrawCubeFace(const CubeFaceDrawEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    const agl::env::CubeCaptureEvent& capture = *event.pCapture;
    const agl::ViewCamera& camera = capture.pViews->pViews[static_cast<s32>(capture.index)];
    const auto drawModel = [&](void* pModel) {
        if (pModel != nullptr) engine::GetCalls().sky_model_draw(pSkyModelDraw, &holder, &camera.frustum, pModel, 0);
    };
    if (event.kind != CubeFaceDrawEvent::Kind_Scene) {
        if (event.kind == CubeFaceDrawEvent::Kind_Second && capture.phase == Phase_AfterKeys) drawModel(pSecondCubeModel);
        return;
    }

    constexpr u32 kOneModelOnly = 2;
    if (capture.pEntry->pUnit->unk12c == kOneModelOnly) {
        if (capture.phase != Phase_BeforeKeys) return;
        *capture.pFlags = 0;
        drawModel(pCubeSkyModel);
    } else if (capture.phase == Phase_End) {
        if ((pBakeLights->flags & BakeLightDraw::Flag_InCubes) == 0) return;
        pBakeLights->Draw(holder, reinterpret_cast<const BakeLightDraw::Views&>(*capture.pViews), capture.index, cubeBakeLightScale, false);
    } else if (capture.phase == Phase_AfterKeys) {
        if ((pSky->flags & Sky::Flags_Drawn) == Sky::Flags_Drawn) {
            SkyCamera skyCamera;
            skyCamera.nearDistance = camera.frustum.nearZ;
            skyCamera.farDistance = camera.frustum.farZ;
            skyCamera.pProjection = &camera.frustum.projection;
            skyCamera.pView = reinterpret_cast<const nn::util::MatrixRowMajor4x3f*>(&camera.frustum.view44);
            gsys::DrawSky(*pFrameSky, holder, 0, skyCamera, cubeSkyScale, true);
        } else {
            drawModel(pSkyModel);
        }
        DrawEffects(holder, capture, camera);
    }
}

}  // namespace gsys
