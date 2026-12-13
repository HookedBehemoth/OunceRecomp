#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_VfxSystemBind.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "engine/engine_System.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/os/os_Tick.h"

namespace gsys {
namespace {

u32 SelectTargetSetIndex(VfxViewKind kind, u32 method, u8 viewFlags) {
    if (kind == VfxViewKind::None) {
        if (method == VfxDrawMethod_23) return 2;
        if (method == VfxDrawMethod_8) return 1;
        return (viewFlags & VfxDrawView::Flag_AltTarget) != 0 ? 1u : 0u;
    }
    if (kind == VfxViewKind::WaterDepth) return 2;
    if (kind == VfxViewKind::Methods11And12) return 1;
    return 0;
}

void ComputeCameraEye(const f32 view[3][4], f32 outEye[3]) {
    outEye[0] = -(view[0][0] * view[0][3] + view[1][0] * view[1][3] + view[2][0] * view[2][3]);
    outEye[1] = -(view[0][1] * view[0][3] + view[1][1] * view[1][3] + view[2][1] * view[2][3]);
    outEye[2] = -(view[0][2] * view[0][3] + view[1][2] * view[1][3] + view[2][2] * view[2][3]);
}

/// setMode: how a context's geometry mode is set
template <typename SetMode>
void ResetGeometryModeIfNeeded(nn::vfx::CameraBlock& cb, const SetMode& setMode) {
    auto* pGfx = static_cast<VfxGfxContext*>(cb.pGfxContext);
    if (!pGfx || pGfx->geometryModeLocked == 1u) return;

    auto* pPassCtx = static_cast<VfxPassContext*>(cb.pPassContext);
    if (!pPassCtx) {
        setMode(*pGfx);
    } else if (pPassCtx->geometryModeDirty != 0) {
        pPassCtx->geometryModeDirty = 0;
        if (pPassCtx->pGfx) {
            setMode(*pPassCtx->pGfx);
        }
        pPassCtx->flags &= ~VfxPassFlag::GeometryModeActive;
    }
}

void BuildViewParam(nn::vfx::ViewParam& viewParam, const nn::vfx::CameraBlock& cb, f32 finishScale) {
    viewParam.InitializeDefaults();

    nn::util::MatrixColumnMajor4x3f viewMatrix;
    nn::util::MatrixColumnMajor4x4f projectionMatrix;
    for (s32 col = 0; col < 4; ++col) {
        viewMatrix.c[col] = {cb.view[0][col], cb.view[1][col], cb.view[2][col], 0.0f};
        projectionMatrix.c[col] = {cb.projection[0][col], cb.projection[1][col], cb.projection[2][col],
                                   cb.projection[3][col]};
    }

    const s32 w = static_cast<s32>(cb.width);
    const s32 h = static_cast<s32>(cb.height);
    viewParam.Build(nn::util::Max(w, 1), nn::util::Max(h, 1), viewMatrix, projectionMatrix, cb.nearPlane, cb.farPlane);
    viewParam.Finish(finishScale, cb.value90);
    viewParam.viewIndex = cb.viewIndex;
    viewParam.reserved01c = 0;
}

/// The camera's eye from its view matrix as the compute pass works it out: the second row's product first, the other
/// two fused into it
void ComputeEyeFused(const f32 view[3][4], f32 outEye[3]) {
    for (s32 i = 0; i < 3; ++i) {
        f32 eye = -view[1][3] * view[1][i];
        eye = nn::util::math::fma(-view[0][i], view[0][3], eye);
        outEye[i] = nn::util::math::fma(-view[2][i], view[2][3], eye);
    }
}

}  // namespace

void CopyCameraToVfxBlock(const agl::ViewCamera& cam, nn::vfx::CameraBlock& cb) {
    nn::util::CopyMemory(cb.view, &cam.viewMatrix, sizeof(cb.view));
    nn::util::CopyMemory(cb.projection, &cam.frustum.projection, sizeof(cb.projection));
    ComputeCameraEye(cb.view, cb.eye);
    cb.nearPlane = cam.frustum.nearZ;
    cb.farPlane = cam.frustum.farZ;
    cb.value8c = cam.frustum.aspect;
    cb.value90 = cam.frustum.fovy;
    cb.value94 = cam.frustum.tanHalfFovy;
    cb.value98 = cam.frustum.offset.x;
    cb.value9c = cam.frustum.offset.y;
    cb.pCameraExtra = &cam.frustum;
}

nn::gfx::DescriptorSlot GetVfxTableSlot(const ViewTextureTable& table) {
    const u32 count = static_cast<u32>(table.copies.size());
    const u32 idx = table.copy < count ? table.copy : 0u;
    return nn::gfx::DescriptorSlot(reinterpret_cast<u64>(table.copies[static_cast<s32>(idx)]));
}

void VfxManager::CallBindFunction(nn::vfx::CameraBlock& cb) {
    if (!pBindFunction) return;
    void* pBind = reinterpret_cast<void*>(pBindFunction);
    if (pBind == engine::addresses.pVfxBindFunction) {
        BindVfxSystemResources(cb);
        ResetGeometryModeIfNeeded(cb, [](VfxGfxContext& gfx) {
            nn::gfx::CommandBuffer(gfx.commandBuffer.GetNativeCommandBuffer()).SetGeometryMode(0);
        });
    } else if (pBindFunction == BindNoVfxSystem) {
        BindNoVfxSystem(pSystem, cb);   // (a manager libs made: VfxManager::Init)
    } else {
        CallVfxBind(engine::GuestCode{reinterpret_cast<u64>(pBind)}, pSystem, cb);   // the game's
    }
}

void VfxManager::DrawMethodDispatch(VfxGfxContext* pGfx, const s32* pGroups, s32 groupCount, u32 methodMask, nn::vfx::CameraBlock& cb,
                                  bool includeLastGroup) {
    if (nn::util::HasAny(flags, VfxManagerFlag::NoDraw)) return;
    // A holder the engine made (the layer step's, which the end pass's methods 6, 29 and 31 draw with) has no host
    // backend in its command buffer's spare word: every effect draw through it went nowhere
    if (pGfx->commandBuffer.GetBackend() == nullptr) {
        OUNCE_DEVIATION(vfx-engine-holder-backend);
        pGfx->commandBuffer.SetBackend(&nn::gfx::GetDefaultCommandBackend());
    }

    const s32 profileCore = static_cast<s32>(engine::WorkerIndex());
    if ((profileOff[profileCore] & 1u) == 0) {
        profileSlot[profileCore] = VfxProfileSlot::Draw;
        profileStart[profileCore] = static_cast<u64>(nn::os::GetSystemTick());
    }

    const s32 core = static_cast<s32>(engine::WorkerIndex());
    CallBindFunction(cb);

    nn::vfx::ViewParam viewParam;
    BuildViewParam(viewParam, cb, pSystem->GetViewParamFinishScale());

    const nn::vfx::DrawContext ctx{&viewParam, &cb, cb.variation, 0};
    const u64 mask64 = methodMask;

    for (s32 k = 0; k < groupCount; ++k) {
        pSystem->BuildDrawList(static_cast<s32>(static_cast<u8>(pGroups[k])), mask64, esetMask, ctx, core);
    }
    if (includeLastGroup) {
        pSystem->BuildDrawList(pSystem->GetLastGroup() & 0xff, mask64, esetMask, ctx, core);
    }

    pSystem->SortDrawList(core);
    pSystem->DrawMethod(&pGfx->commandBuffer, pSystem->GetDrawPass(), mask64, ctx, core);
    pSystem->ResetDrawList(core);

    const s32 endCore = static_cast<s32>(engine::WorkerIndex());
    if ((profileOff[endCore] & 1u) == 0) {
        const u64 elapsed = static_cast<u64>(nn::os::GetSystemTick()) - profileStart[endCore];
        ProfileTicks(profileSlot[endCore]) += elapsed;
        profileSlot[endCore] = VfxProfileSlot::None;
    }
}

// gsys_vfx_compute
void VfxManager::DispatchCompute(agl::DrawHolder& holder, const RmViewRecord& view, const RenderPassConfig& config,
                                 u32 point) {
    const auto beginProfile = [this](VfxProfileSlot slot) {
        const s32 core = static_cast<s32>(engine::WorkerIndex());
        if ((profileOff[core] & 1u) != 0) return;
        profileSlot[core] = slot;
        profileStart[core] = static_cast<u64>(nn::os::GetSystemTick());
    };
    const auto endProfile = [this] {
        const s32 core = static_cast<s32>(engine::WorkerIndex());
        if ((profileOff[core] & 1u) != 0) return;
        const u64 elapsed = static_cast<u64>(nn::os::GetSystemTick()) - profileStart[core];
        ProfileTicks(profileSlot[core]) += elapsed;
        profileSlot[core] = VfxProfileSlot::None;
    };

    beginProfile(VfxProfileSlot::Bind);
    // The view's first camera, at the size of its linear depth, recorded into the holder; no pass or target of a draw
    nn::vfx::CameraBlock cb;
    CopyCameraToVfxBlock(view.pCameras[0], cb);
    ComputeEyeFused(cb.view, cb.eye);
    const agl::TextureData& depth = config.GetEntry(view.viewSlot).depthBuffer.linearDepth;
    cb.width = static_cast<f32>(depth.GetWidth());
    cb.height = static_cast<f32>(depth.GetHeight());
    cb.method = VfxDrawMethod_None;
    cb.texture = nn::gfx::DescriptorSlot(0);   // (zero, not the invalid slot)
    cb.targetD0 = -1;
    cb.targetD4 = -1;
    cb.pGroups = view.pShadowHolder;
    cb.pGfxContext = &holder.GetJobHolder();
    CallBindFunction(cb);
    // (with NoTailCall clear the game calls f_83539260 here, an empty function)
    endProfile();

    beginProfile(VfxProfileSlot::Compute);
    const nn::vfx::ComputeView computeView{nullptr, &cb};
    pSystem->DispatchCompute(&holder.GetJobHolder().commandBuffer, 0, pSystem->GetDrawPass(), point, computeView,
                             static_cast<s32>(engine::WorkerIndex()));
    endProfile();
}

void DrawVfxByMethod(const VfxFogSet& fog, VfxGfxContext* pGfx, u32 index, u32 method, const VfxDrawView& view,
                     const VfxViewSet& views, u32 width, u32 height) {
    static_cast<VfxManager*>(scene::GetVfxManager())->DrawByMethod(fog, pGfx, index, method, view, views, width, height);
}

void VfxManager::DrawSceneMethod(const VfxDrawView& view, VfxGfxContext* pGfx, const VfxViewSet& views, u32 method,
                                 u32 variation, const void*, VfxPassContext* pPassCtx, VfxViewKind kind) {
    auto* pManager = static_cast<VfxManager*>(scene::GetVfxManager());
    DrawSceneMethod(view, pGfx, views, method, variation, pPassCtx, kind, pManager, pManager);
}

void VfxManager::DrawByMethod(const VfxFogSet& fog, VfxGfxContext* pGfx, u32 index, u32 method,
                              const VfxDrawView& view, const VfxViewSet& views, u32 width, u32 height) {
    if (fog.active != 1u || !view.IsVfxEnabled()) return;

    const u32 mask = 1u << (method & 31u);
    if ((methodEnable & mask) == 0) return;
    if (!pSystem->HasGroupEmitters(0, mask) && !pSystem->HasGroupEmitters(pSystem->GetLastGroup(), mask)) {
        return;
    }

    const VfxViewRecord& viewRec = views.GetRecord(index);
    const s32 core = static_cast<s32>(engine::WorkerIndex());
    pSystem->SetCoreSlot(core, nn::gfx::DescriptorSlot(static_cast<u64>(viewRec.viewportSlots[0].coreSlot)));

    u32 tableIndex = 0x1e;
    if (method == VfxDrawMethod_FogPrePass) {
        const VfxFogRecord& fogRec = fog.GetRecord(index);
        pSystem->SetCoreTexture(core, nn::gfx::DescriptorSlot(static_cast<u64>(fogRec.pTarget->textureSlot)));
        tableIndex = 0x1d;
    } else {
        pSystem->SetCoreTexture(core, nn::gfx::DescriptorSlot(static_cast<u64>(viewRec.altTargets[0].colorTextureSlot)));
    }

    nn::vfx::CameraBlock cb{};
    CopyCameraToVfxBlock(view.pCameras[1], cb);
    const auto& m = cb.view;
    for (s32 i = 0; i < 3; ++i) {   // (the order of the sum is this function's own)
        cb.eye[i] = nn::util::math::fma(-m[2][i], m[2][3], -nn::util::math::fma(m[1][3], m[1][i], m[0][i] * m[0][3]));
    }
    cb.width = static_cast<f32>(width);
    cb.height = static_cast<f32>(height);
    cb.cullPlaneSetIndex = -1;
    cb.pGfxContext = pGfx;
    cb.viewIndex = index;
    cb.method = method;
    cb.variation = 0;

    const u32 tableCount = static_cast<u32>(view.textureTables.size());
    const u32 clampedTable = tableIndex < tableCount ? tableIndex : 0u;
    cb.texture = GetVfxTableSlot(view.textureTables[static_cast<s32>(clampedTable)]);
    cb.targetD0 = -1;
    cb.targetD4 = -1;
    cb.pGroups = view.pShadowHolder;
    cb.pPassContext = nullptr;

    DrawMethodDispatch(pGfx, view.pShadowHolder->vfxGroups, view.pShadowHolder->vfxGroupCount, mask, cb, true);
}

void VfxManager::DrawSceneMethod(const VfxDrawView& view, VfxGfxContext* pGfx, const VfxViewSet& views, u32 method,
                                 u32 variation, VfxPassContext* pPassCtx, VfxViewKind kind, const VfxManager* pGateMgr,
                                 VfxManager* pMgr) {
    if (!view.IsVfxEnabled() || !pGateMgr) return;

    const u32 mask = 1u << (method & 31u);
    if ((pGateMgr->methodEnable & mask) == 0) return;

    const VfxGroupSet* pGroups = view.pShadowHolder;
    bool hasAny = false;
    for (s32 i = 0; i < pGroups->vfxGroupCount && !hasAny; ++i) {
        hasAny = pGateMgr->pSystem->HasGroupEmitters(pGroups->vfxGroups[i], mask);
    }
    if (!hasAny && !pGateMgr->pSystem->HasGroupEmitters(pGateMgr->pSystem->GetLastGroup(), mask)) {
        return;
    }
    if (!pMgr) return;

    const VfxViewRecord& viewRec = views.GetRecord(view.viewSlot);
    const VfxRenderTarget* pTarget = nullptr;
    if (pPassCtx && nn::util::HasAny(pPassCtx->flags, VfxPassFlag::OwnTargets)) {
        u32 idx = VfxPassTargets::DefaultTargetIndex;
        if (nn::util::HasAny(pMgr->flags, VfxManagerFlag::AltTargets)) {
            const bool useAlt = kind == VfxViewKind::None
                ? (method == VfxDrawMethod_23 || method == VfxDrawMethod_8 ||
                   (view.vfxFlags & RmViewRecord::Flag_AltTarget) != 0)
                : (kind == VfxViewKind::Methods11And12 || kind == VfxViewKind::WaterDepth);
            idx = useAlt ? VfxPassTargets::SecondaryAltTargetIndex : VfxPassTargets::PrimaryAltTargetIndex;
        }
        pTarget = pPassCtx->pTargets->pTargets[idx];
    } else if (!nn::util::HasAny(pMgr->flags, VfxManagerFlag::AltTargets)) {
        pTarget = &viewRec.defaultTarget;
    } else {
        pTarget = &viewRec.altTargets[SelectTargetSetIndex(kind, method, view.vfxFlags)].target;
    }

    const s32 core = static_cast<s32>(engine::WorkerIndex());
    pMgr->pSystem->SetCoreSlot(core, nn::gfx::DescriptorSlot(static_cast<u64>(viewRec.viewportSlots[1].coreSlot)));
    pMgr->pSystem->SetCoreTexture(core, nn::gfx::DescriptorSlot(static_cast<u64>(pTarget->textureSlot)));

    nn::vfx::CameraBlock cb{};
    cb.pGroups = pGroups;
    cb.viewIndex = view.viewSlot;
    cb.method = method;
    cb.variation = variation;
    cb.cullPlaneSetIndex = -1;
    cb.targetD0 = -1;
    cb.targetD4 = -1;

    const u32 camIdx = pPassCtx ? pPassCtx->cameraIndex : 0u;
    CopyCameraToVfxBlock(view.pCameras[camIdx], cb);
    const auto& m = cb.view;
    for (s32 i = 0; i < 3; ++i) {   // (the order of the sum is this function's own)
        cb.eye[i] = nn::util::math::fma(-m[2][i], m[2][3], nn::util::math::fma(-m[0][i], m[0][3], -m[1][3] * m[1][i]));
    }

    const u32 targetSetIdx = nn::util::HasAny(pMgr->flags, VfxManagerFlag::AltTargets) ? SelectTargetSetIndex(kind, method, view.vfxFlags) : 0u;
    const nn::util::Float2 vpSize = viewRec.viewportSlots[targetSetIdx].viewport.GetSize();
    cb.width = vpSize.x;
    cb.height = vpSize.y;
    cb.pGfxContext = pGfx;
    cb.pPassContext = pPassCtx;
    cb.texture = GetVfxTableSlot(view.textureTables[0]);

    if (pPassCtx && nn::util::HasAny(pPassCtx->flags, VfxPassFlag::OwnTargets)) {
        const u32 slotIdx = !nn::util::HasAny(pMgr->flags, VfxManagerFlag::AltTargets)
            ? VfxPassTargets::DefaultTargetIndex
            : (targetSetIdx == 0 ? VfxPassTargets::PrimaryAltTargetIndex : VfxPassTargets::SecondaryAltTargetIndex);
        cb.texture = pPassCtx->texture;
        cb.targetD0 = pPassCtx->pTargets->slots[VfxPassTargets::ColorTargetSlotIndex].targetIndex;
        cb.targetD4 = pPassCtx->pTargets->slots[slotIdx].targetIndex;
    }

    const bool includeLast = (view.vfxFlags & RmViewRecord::Flag_IncludeLastGroup) != 0;
    pMgr->DrawMethodDispatch(pGfx, pGroups->vfxGroups, pGroups->vfxGroupCount, mask, cb, includeLast);
}

}  // namespace gsys
