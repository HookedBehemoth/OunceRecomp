#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// What the 3D layer still calls in the game, by the label of the game's function (the bodies are the
// boundary's, engine/engine_Boundary.h)

namespace agl { struct DrawHolder; }

namespace gsys {

GUEST_CALL(object3100_view_end) void EndViewObject3100(void* pObject, u32 viewSlot);
GUEST_CALL(reflection_view_end) void EndReflectionView(void* pReflection, u32 viewSlot);
GUEST_CALL(view_item_object90_end) void EndViewObject90(void* pObject, s32 view);
GUEST_CALL(view_targets_free) void FreeViewTargets(void* pConfig, u32 viewSlot, u32 targets);
GUEST_CALL(view_targets_free_at_effects) void FreeViewTargetsAtEffects(void* pDeferred, void* pView);
GUEST_CALL(view_helper_object78_draw) void DrawViewObject78(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pBuffer, void* pUnk);
GUEST_CALL(debug_values_make) void MakeDebugValues(void* pValues, void* pView, void* pConfig);
GUEST_CALL(debug_object_draw_a) void DrawDebugObject(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pValues);
GUEST_CALL(post60_view_end) void EndPost60View(void* pObject, u32 viewSlot, u32 unk);
GUEST_CALL(reduced_depth_draw) void DrawReducedDepthInGame(void* pDepthBuffer, agl::DrawHolder& holder, u32 flagsA, u32 flagsB);
GUEST_CALL(frame_filter_draw) void DrawFrameFilter(void* pFilter, agl::DrawHolder& holder, u32 viewSlot, void* pArguments);
GUEST_CALL(view_turn_copy) void CopyTurnedView(void* pTurns, agl::DrawHolder& holder, u32 view, void* pBuffer, void* pViewport);
GUEST_CALL(debug_view_write) void WriteDebugView(void* pObject, void* pView, void* pConfig);
GUEST_CALL(debug_view_flip) void FlipDebugView(void* pObject, void* pView);
GUEST_CALL(render_job_record) void RecordRenderJobInGame(void* pQueue, agl::DrawHolder& holder, u64 pool, const void* pKey, const void* pPass, const void* pRange, void* pArg);
GUEST_CALL(render_job_report) void ReportRenderJob(void* pObject, void* pArg);
GUEST_CALL(grid_occluder_draw) void DrawGridOccluder(void* pOccluder, agl::DrawHolder& holder, void* pBuffer, void* pViewport);
GUEST_CALL(pass_view_items) void DrawViewItems(void* pItemRenderer, agl::DrawHolder& holder, void* pView, void* pConfig, void* pShadow);
GUEST_CALL(pass_view_items_light) void DrawViewItemsLight(void* pItemRenderer, agl::DrawHolder& holder, s32 view, void* pConfig, void* pReceiver, void* pLight);
GUEST_CALL(pass_deferred_shading_begin) bool BeginDeferredShading(void* pDeferred, agl::DrawHolder& holder, void* pView);
GUEST_CALL(pass_deferred_shading_end) void EndDeferredShading(void* pDeferred, agl::DrawHolder& holder, void* pView);
GUEST_CALL(vfx_compute_after) void DispatchVfxAfter(void* pVfx, agl::DrawHolder& holder, void* pView, void* pConfig, u32 point);
GUEST_CALL(gsys_vfx_compute) void DispatchVfx(void* pVfx, agl::DrawHolder& holder, void* pView, void* pConfig, u32 point);
GUEST_CALL(pass_occlusion_grid_gather) void GatherOcclusionGrid(void* pBuffer, agl::DrawHolder& holder);
GUEST_CALL(gbuffer_depth_resolve) void ResolveGBufferDepth(void* pFormat, agl::DrawHolder& holder, s32 set, u32 kind);
GUEST_CALL(linear_depth_steps) void DrawLinearDepthSteps(void* pDeferred, agl::DrawHolder& holder, s32 point, void* pView);
GUEST_CALL(pass_pre_deferred_begin) bool BeginPreDeferred(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pProbeCapture);
GUEST_CALL(pass_pre_deferred_bind) void BindPreDeferred(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pProbeCapture);
GUEST_CALL(shading_set_bind) void BindShadingSet(void* pShading, agl::DrawHolder& holder, s32 view);
GUEST_CALL(shading_set_bind_cleared) void BindClearedShadingSet(void* pShading, agl::DrawHolder& holder, s32 view);
GUEST_CALL(pass_before_xlu) void DrawBeforeXlu(void* pDeferred, agl::DrawHolder& holder, void* pView);
GUEST_CALL(shadow_cascade_debug_draw) void DrawCascadeDebug(void* pRecord, agl::DrawHolder& holder, void* pFit, const void* pCamera, const void* pProjection);
GUEST_CALL(shadow_target_debug_draw) void DrawShadowTargetDebug(void* pTarget, agl::DrawHolder& holder, u32 cascade, const void* pMatrix, const void* pCamera, const void* pProjection);

}  // namespace gsys
