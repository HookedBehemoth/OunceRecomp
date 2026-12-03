#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_VfxSystemBind.h"

#include <algorithm>
#include <cmath>

#include "engine/engine_Calls.h"
#include "nn/util/util_Memory.h"
#include "nvn/nvn_Procs.h"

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
        pPassCtx->flags &= ~VfxPassContext::Flag_GeometryModeActive;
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
    viewParam.Build(std::max(w, 1), std::max(h, 1), viewMatrix, projectionMatrix, cb.nearPlane, cb.farPlane);
    viewParam.Finish(finishScale, cb.value90);
    viewParam.viewIndex = cb.viewIndex;
    viewParam.reserved01c = 0;
}

}  // namespace

void VfxCameraRecord::CopyToCameraBlock(nn::vfx::CameraBlock& cb) const {
    nn::util::CopyMemory(cb.view, view, sizeof(cb.view));
    nn::util::CopyMemory(cb.projection, projection, sizeof(cb.projection));
    ComputeCameraEye(cb.view, cb.eye);
    cb.nearPlane = nearPlane;
    cb.farPlane = farPlane;
    cb.value8c = value8c;
    cb.value90 = value90;
    cb.value94 = value94;
    cb.value98 = value98;
    cb.value9c = value9c;
    cb.pCameraExtra = cameraExtra;
}

void BindVfxSystem(nn::vfx::System* /*pSystem*/, nn::vfx::CameraBlock& cb) {
    BindVfxSystemShaderResources(cb);
    ResetGeometryModeIfNeeded(cb, [](VfxGfxContext& gfx) { gfx.commandBuffer.SetGeometryMode(0); });
}

void VfxManager::DrawMethodDispatch(VfxGfxContext* pGfx, const s32* pGroups, s32 groupCount, u32 methodMask,
                                    nn::vfx::CameraBlock& cb, bool includeLastGroup) {
    if ((flags & Flag_NoDraw) != 0) return;

    const s32 profileCore = GetVfxCoreNumber();
    if ((profileOff[profileCore] & 1u) == 0) {
        profileSlot[profileCore] = 2;
        profileStart[profileCore] = GetVfxSystemTick();
    }

    const s32 core = GetVfxCoreNumber();
    if (pBindFunction) {
        pBindFunction(pSystem, cb);
    }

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

    const s32 endCore = GetVfxCoreNumber();
    if ((profileOff[endCore] & 1u) == 0) {
        const u64 elapsed = GetVfxSystemTick() - profileStart[endCore];
        const s32 slot = profileSlot[endCore];
        profileTicks[slot] += elapsed;
        profileSlot[endCore] = -1;
    }
}

void VfxManager::DrawEngineMethod(VfxGfxContext* pGfx, const s32* pGroups, s32 groupCount, u32 methodMask, nn::vfx::CameraBlock& cb,
                                  bool includeLastGroup) {
    if ((flags & Flag_NoDraw) != 0) return;

    const engine::Calls& calls = engine::GetCalls();
    const s32 profileCore = static_cast<s32>(calls.worker_index());
    if ((profileOff[profileCore] & 1u) == 0) {
        profileSlot[profileCore] = 2;
        profileStart[profileCore] = calls.system_tick();
    }

    const s32 core = static_cast<s32>(calls.worker_index());
    if (pBindFunction) {
        void* pBind = reinterpret_cast<void*>(pBindFunction);
        if (pBind == engine::GetAddresses().pVfxBindFunction) {
            BindVfxSystemResources(cb);
            ResetGeometryModeIfNeeded(cb, [](VfxGfxContext& gfx) {
                nvn::GetProcs().CommandBufferSetGeometryProcessingMode(gfx.commandBuffer.GetNativeCommandBuffer(), 0);
            });
        } else {
            calls.vfx_bind(pBind, pSystem, &cb);
        }
    }

    nn::vfx::ViewParam viewParam;
    BuildViewParam(viewParam, cb, pSystem->GetViewParamFinishScale());

    const nn::vfx::DrawContext ctx{&viewParam, &cb, cb.variation, 0};
    const u64 mask64 = methodMask;

    for (s32 k = 0; k < groupCount; ++k) {
        pSystem->BuildEngineDrawList(static_cast<s32>(static_cast<u8>(pGroups[k])), mask64, esetMask, ctx, core);
    }
    if (includeLastGroup) {
        pSystem->BuildEngineDrawList(pSystem->GetLastGroup() & 0xff, mask64, esetMask, ctx, core);
    }

    pSystem->SortDrawList(core);
    pSystem->DrawEngineMethod(&pGfx->commandBuffer, pSystem->GetDrawPass(), mask64, ctx, core);
    pSystem->ResetDrawList(core);

    const s32 endCore = static_cast<s32>(calls.worker_index());
    if ((profileOff[endCore] & 1u) == 0) {
        const u64 elapsed = calls.system_tick() - profileStart[endCore];
        const s32 slot = profileSlot[endCore];
        profileTicks[slot] += elapsed;
        profileSlot[endCore] = -1;
    }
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
    const engine::Calls& calls = engine::GetCalls();
    const s32 core = static_cast<s32>(calls.worker_index());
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
    view.pCameras[1].CopyToCameraBlock(cb);
    const auto& m = cb.view;
    for (s32 i = 0; i < 3; ++i) {   // (the order of the sum is this function's own)
        cb.eye[i] = std::fma(-m[2][i], m[2][3], -std::fma(m[1][3], m[1][i], m[0][i] * m[0][3]));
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
    cb.texture = view.textureTables[static_cast<s32>(clampedTable)].GetCurrentTexture();
    cb.targetD0 = -1;
    cb.targetD4 = -1;
    cb.pGroups = view.pGroups;
    cb.pPassContext = nullptr;

    DrawEngineMethod(pGfx, view.pGroups->groups, view.pGroups->count, mask, cb, true);
}

void VfxManager::DrawSceneMethod(const VfxDrawView& view, VfxGfxContext* pGfx, const VfxViewSet& views, u32 method,
                                 u32 variation, VfxPassContext* pPassCtx, VfxViewKind kind, const VfxManager* pGateMgr,
                                 VfxManager* pMgr) {
    if (!view.IsVfxEnabled() || !pGateMgr) return;

    const u32 mask = 1u << (method & 31u);
    if ((pGateMgr->methodEnable & mask) == 0) return;

    const VfxGroupSet* pGroups = view.pGroups;
    bool hasAny = false;
    for (s32 i = 0; i < pGroups->count && !hasAny; ++i) {
        hasAny = pGateMgr->pSystem->HasGroupEmitters(pGroups->groups[i], mask);
    }
    if (!hasAny && !pGateMgr->pSystem->HasGroupEmitters(pGateMgr->pSystem->GetLastGroup(), mask)) {
        return;
    }
    if (!pMgr) return;

    const VfxViewRecord& viewRec = views.GetRecord(view.index);
    const VfxRenderTarget* pTarget = nullptr;
    if (pPassCtx && (pPassCtx->flags & VfxPassContext::Flag_OwnTargets) != 0) {
        u32 idx = VfxPassTargets::DefaultTargetIndex;
        if ((pMgr->flags & Flag_AltTargets) != 0) {
            const bool useAlt = kind == VfxViewKind::None
                ? (method == VfxDrawMethod_23 || method == VfxDrawMethod_8 ||
                   (view.flags & VfxDrawView::Flag_AltTarget) != 0)
                : (kind == VfxViewKind::Methods11And12 || kind == VfxViewKind::WaterDepth);
            idx = useAlt ? VfxPassTargets::SecondaryAltTargetIndex : VfxPassTargets::PrimaryAltTargetIndex;
        }
        pTarget = pPassCtx->pTargets->pTargets[idx];
    } else if ((pMgr->flags & Flag_AltTargets) == 0) {
        pTarget = &viewRec.defaultTarget;
    } else {
        pTarget = &viewRec.altTargets[SelectTargetSetIndex(kind, method, view.flags)].target;
    }

    const engine::Calls& calls = engine::GetCalls();
    const s32 core = static_cast<s32>(calls.worker_index());
    pMgr->pSystem->SetCoreSlot(core, nn::gfx::DescriptorSlot(static_cast<u64>(viewRec.viewportSlots[1].coreSlot)));
    pMgr->pSystem->SetCoreTexture(core, nn::gfx::DescriptorSlot(static_cast<u64>(pTarget->textureSlot)));

    nn::vfx::CameraBlock cb{};
    cb.pGroups = pGroups;
    cb.viewIndex = view.index;
    cb.method = method;
    cb.variation = variation;
    cb.cullPlaneSetIndex = -1;
    cb.targetD0 = -1;
    cb.targetD4 = -1;

    const u32 camIdx = pPassCtx ? pPassCtx->cameraIndex : 0u;
    view.pCameras[camIdx].CopyToCameraBlock(cb);
    const auto& m = cb.view;
    for (s32 i = 0; i < 3; ++i) {   // (the order of the sum is this function's own)
        cb.eye[i] = std::fma(-m[2][i], m[2][3], std::fma(-m[0][i], m[0][3], -m[1][3] * m[1][i]));
    }

    const u32 targetSetIdx = (pMgr->flags & Flag_AltTargets) != 0 ? SelectTargetSetIndex(kind, method, view.flags) : 0u;
    const nn::util::Float2 vpSize = viewRec.viewportSlots[targetSetIdx].viewport.GetSize();
    cb.width = vpSize.x;
    cb.height = vpSize.y;
    cb.pGfxContext = pGfx;
    cb.pPassContext = pPassCtx;
    cb.texture = view.textureTables[0].GetCurrentTexture();

    if (pPassCtx && (pPassCtx->flags & VfxPassContext::Flag_OwnTargets) != 0) {
        const u32 slotIdx = (pMgr->flags & Flag_AltTargets) == 0
            ? VfxPassTargets::DefaultTargetIndex
            : (targetSetIdx == 0 ? VfxPassTargets::PrimaryAltTargetIndex : VfxPassTargets::SecondaryAltTargetIndex);
        cb.texture = pPassCtx->texture;
        cb.targetD0 = pPassCtx->pTargets->slots[VfxPassTargets::ColorTargetSlotIndex].targetIndex;
        cb.targetD4 = pPassCtx->pTargets->slots[slotIdx].targetIndex;
    }

    const bool includeLast = (view.flags & VfxDrawView::Flag_IncludeLastGroup) != 0;
    pMgr->DrawEngineMethod(pGfx, pGroups->groups, pGroups->count, mask, cb, includeLast);
}

}  // namespace gsys
