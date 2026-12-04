#pragma once

#include "nn/types.h"

// What the 3D layer still calls in the game, by the label of the game's function (hrhost/game_layer3d.cpp)

namespace agl { struct DrawHolder; }

namespace gsys {

void EndStaticShadow(void* pShadow, agl::DrawHolder& holder);   // pass_static_shadow_end
void EndViewObject3100(void* pObject, u32 viewSlot);   // object3100_view_end
void EndReflectionView(void* pReflection, u32 viewSlot);   // reflection_view_end
void EndViewObject90(void* pObject, s32 view);   // view_item_object90_end
void FreeViewTargets(void* pConfig, u32 viewSlot, u32 targets);   // view_targets_free
void FreeViewTargetsAtEffects(void* pDeferred, void* pView);   // view_targets_free_at_effects
void DrawViewObject78(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pBuffer, void* pUnk);   // view_helper_object78_draw
void MakeDebugValues(void* pValues, void* pView, void* pConfig);   // debug_values_make
void DrawDebugObject(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pValues);   // debug_object_draw_a
void EndPost60View(void* pObject, u32 viewSlot, u32 unk);   // post60_view_end
void DrawReducedDepthInGame(void* pDepthBuffer, agl::DrawHolder& holder, u32 flagsA, u32 flagsB);   // reduced_depth_draw
void OutputLayer3DFrame(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pHelper, u32 result);   // layer3d_frame_output
void CopyTurnedView(void* pTurns, agl::DrawHolder& holder, u32 view, void* pBuffer, void* pViewport);   // view_turn_copy
void WriteDebugView(void* pObject, void* pView, void* pConfig);   // debug_view_write
void FlipDebugView(void* pObject, void* pView);   // debug_view_flip
void RecordRenderJobInGame(void* pQueue, agl::DrawHolder& holder, u64 pool, const void* pKey, const void* pPass, const void* pRange, void* pArg);   // render_job_record
void ReportRenderJob(void* pObject, void* pArg);   // render_job_report
void DrawSunShadowInGame(void* pShadow, agl::DrawHolder& holder, void* pView);   // pass_sun_shadow
void DrawGridOccluder(void* pOccluder, agl::DrawHolder& holder, void* pBuffer, void* pViewport);   // grid_occluder_draw
void DrawProbeCaptureStep4(void* pProbeCapture, agl::DrawHolder& holder, void* pView, void* pConfig, u32 noVolumeMask);   // probe_capture_step4
void DrawShadowAfterAo(void* pShadow, agl::DrawHolder& holder, void* pView, void* pConfig);   // pass_shadow_after_ao
void DrawViewItems(void* pItemRenderer, agl::DrawHolder& holder, void* pView, void* pConfig, void* pShadow);   // pass_view_items
void DrawViewItemsLight(void* pItemRenderer, agl::DrawHolder& holder, s32 view, void* pConfig, void* pReceiver, void* pLight);   // pass_view_items_light
bool BeginDeferredShading(void* pDeferred, agl::DrawHolder& holder, void* pView);   // pass_deferred_shading_begin
void EndDeferredShading(void* pDeferred, agl::DrawHolder& holder, void* pView);   // pass_deferred_shading_end
void DispatchVfxAfter(void* pVfx, agl::DrawHolder& holder, void* pView, void* pConfig, u32 point);   // vfx_compute_after
void DispatchVfx(void* pVfx, agl::DrawHolder& holder, void* pView, void* pConfig, u32 point);   // gsys_vfx_compute
void GatherOcclusionGrid(void* pBuffer, agl::DrawHolder& holder);   // pass_occlusion_grid_gather
void ResolveGBufferDepth(void* pFormat, agl::DrawHolder& holder, s32 set, u32 kind);   // gbuffer_depth_resolve
void DrawLinearDepthSteps(void* pDeferred, agl::DrawHolder& holder, s32 point, void* pView);   // linear_depth_steps
bool BeginPreDeferred(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pProbeCapture);   // pass_pre_deferred_begin
void BindPreDeferred(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pProbeCapture);   // pass_pre_deferred_bind
void BindShadingSet(void* pShading, agl::DrawHolder& holder, s32 view);   // shading_set_bind
void BindClearedShadingSet(void* pShading, agl::DrawHolder& holder, s32 view);   // shading_set_bind_cleared
void DrawBeforeXlu(void* pDeferred, agl::DrawHolder& holder, void* pView);   // pass_before_xlu
void DrawCascadeDebug(void* pRecord, agl::DrawHolder& holder, void* pFit, const void* pCamera, const void* pProjection);   // shadow_cascade_debug_draw
void DrawShadowTargetDebug(void* pTarget, agl::DrawHolder& holder, u32 cascade, const void* pMatrix, const void* pCamera, const void* pProjection);   // shadow_target_debug_draw

}  // namespace gsys
