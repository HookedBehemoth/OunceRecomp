// The game's functions of gsys_GameLayer3D.h
#include "agl/agl_DrawHolder.h"
#include "game_call.h"
#include "gsys/gsys_GameLayer3D.h"

using hrhost::CallGame;

namespace gsys {

void EndStaticShadow(void* pShadow, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(pass_static_shadow_end), pShadow, &holder); }
void EndViewObject3100(void* pObject, u32 viewSlot) { CallGame<void>(GAME_FUNCTION(object3100_view_end), pObject, viewSlot); }
void EndReflectionView(void* pReflection, u32 viewSlot) { CallGame<void>(GAME_FUNCTION(reflection_view_end), pReflection, viewSlot); }
void EndViewObject90(void* pObject, s32 view) { CallGame<void>(GAME_FUNCTION(view_item_object90_end), pObject, view); }
void FreeViewTargets(void* pConfig, u32 viewSlot, u32 targets) { CallGame<void>(GAME_FUNCTION(view_targets_free), pConfig, viewSlot, targets); }
void FreeViewTargetsAtEffects(void* pDeferred, void* pView) { CallGame<void>(GAME_FUNCTION(view_targets_free_at_effects), pDeferred, pView); }
void DrawViewObject78(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pBuffer, void* pUnk) { CallGame<void>(GAME_FUNCTION(view_helper_object78_draw), pObject, &holder, viewSlot, pBuffer, pUnk); }
void MakeDebugValues(void* pValues, void* pView, void* pConfig) { CallGame<void>(GAME_FUNCTION(debug_values_make), pValues, pView, pConfig); }
void DrawDebugObject(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pValues) { CallGame<void>(GAME_FUNCTION(debug_object_draw_a), pObject, &holder, viewSlot, pValues); }
void EndPost60View(void* pObject, u32 viewSlot, u32 unk) { CallGame<void>(GAME_FUNCTION(post60_view_end), pObject, viewSlot, unk); }
void DrawReducedDepthInGame(void* pDepthBuffer, agl::DrawHolder& holder, u32 flagsA, u32 flagsB) { CallGame<void>(GAME_FUNCTION(reduced_depth_draw), pDepthBuffer, &holder, flagsA, flagsB); }
void OutputLayer3DFrame(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pHelper, u32 result) { CallGame<void>(GAME_FUNCTION(layer3d_frame_output), pDeferred, &holder, pView, pHelper, result); }
void CopyTurnedView(void* pTurns, agl::DrawHolder& holder, u32 view, void* pBuffer, void* pViewport) { CallGame<void>(GAME_FUNCTION(view_turn_copy), pTurns, &holder, view, pBuffer, pViewport); }
void WriteDebugView(void* pObject, void* pView, void* pConfig) { CallGame<void>(GAME_FUNCTION(debug_view_write), pObject, pView, pConfig); }
void FlipDebugView(void* pObject, void* pView) { CallGame<void>(GAME_FUNCTION(debug_view_flip), pObject, pView); }
void RecordRenderJobInGame(void* pQueue, agl::DrawHolder& holder, u64 pool, const void* pKey, const void* pPass, const void* pRange, void* pArg) { CallGame<void>(GAME_FUNCTION(render_job_record), pQueue, &holder, pool, pKey, pPass, pRange, pArg); }
void ReportRenderJob(void* pObject, void* pArg) { CallGame<void>(GAME_FUNCTION(render_job_report), pObject, pArg); }
void DrawSunShadowInGame(void* pShadow, agl::DrawHolder& holder, void* pView) { CallGame<void>(GAME_FUNCTION(pass_sun_shadow), pShadow, &holder, pView); }
void DrawGridOccluder(void* pOccluder, agl::DrawHolder& holder, void* pBuffer, void* pViewport) { CallGame<void>(GAME_FUNCTION(grid_occluder_draw), pOccluder, &holder, pBuffer, pViewport); }
void DrawProbeCaptureStep4(void* pProbeCapture, agl::DrawHolder& holder, void* pView, void* pConfig, u32 noVolumeMask) { CallGame<void>(GAME_FUNCTION(probe_capture_step4), pProbeCapture, &holder, pView, pConfig, noVolumeMask); }
void DrawShadowAfterAo(void* pShadow, agl::DrawHolder& holder, void* pView, void* pConfig) { CallGame<void>(GAME_FUNCTION(pass_shadow_after_ao), pShadow, &holder, pView, pConfig); }
void DrawViewItems(void* pItemRenderer, agl::DrawHolder& holder, void* pView, void* pConfig, void* pShadow) { CallGame<void>(GAME_FUNCTION(pass_view_items), pItemRenderer, &holder, pView, pConfig, pShadow); }
void DrawViewItemsLight(void* pItemRenderer, agl::DrawHolder& holder, s32 view, void* pConfig, void* pReceiver, void* pLight) { CallGame<void>(GAME_FUNCTION(pass_view_items_light), pItemRenderer, &holder, view, pConfig, pReceiver, pLight); }
bool BeginDeferredShading(void* pDeferred, agl::DrawHolder& holder, void* pView) { return (CallGame<u32>(GAME_FUNCTION(pass_deferred_shading_begin), pDeferred, &holder, pView) & 1) != 0; }
void EndDeferredShading(void* pDeferred, agl::DrawHolder& holder, void* pView) { CallGame<void>(GAME_FUNCTION(pass_deferred_shading_end), pDeferred, &holder, pView); }
void DispatchVfxAfter(void* pVfx, agl::DrawHolder& holder, void* pView, void* pConfig, u32 point) { CallGame<void>(GAME_FUNCTION(vfx_compute_after), pVfx, &holder, pView, pConfig, point); }
void DispatchVfx(void* pVfx, agl::DrawHolder& holder, void* pView, void* pConfig, u32 point) { CallGame<void>(GAME_FUNCTION(gsys_vfx_compute), pVfx, &holder, pView, pConfig, point); }
void GatherOcclusionGrid(void* pBuffer, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(pass_occlusion_grid_gather), pBuffer, &holder); }
void ResolveGBufferDepth(void* pFormat, agl::DrawHolder& holder, s32 set, u32 kind) { CallGame<void>(GAME_FUNCTION(gbuffer_depth_resolve), pFormat, &holder, set, kind); }
void DrawLinearDepthSteps(void* pDeferred, agl::DrawHolder& holder, s32 point, void* pView) { CallGame<void>(GAME_FUNCTION(linear_depth_steps), pDeferred, &holder, point, pView); }
bool BeginPreDeferred(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pProbeCapture) { return (CallGame<u32>(GAME_FUNCTION(pass_pre_deferred_begin), pDeferred, &holder, pView, pProbeCapture) & 1) != 0; }
void BindPreDeferred(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pProbeCapture) { CallGame<void>(GAME_FUNCTION(pass_pre_deferred_bind), pDeferred, &holder, pView, pProbeCapture); }
void BindShadingSet(void* pShading, agl::DrawHolder& holder, s32 view) { CallGame<void>(GAME_FUNCTION(shading_set_bind), pShading, &holder, view); }
void BindClearedShadingSet(void* pShading, agl::DrawHolder& holder, s32 view) { CallGame<void>(GAME_FUNCTION(shading_set_bind_cleared), pShading, &holder, view); }
void DrawBeforeXlu(void* pDeferred, agl::DrawHolder& holder, void* pView) { CallGame<void>(GAME_FUNCTION(pass_before_xlu), pDeferred, &holder, pView); }
void DrawCascadeDebug(void* pRecord, agl::DrawHolder& holder, void* pFit, const void* pCamera, const void* pProjection) { CallGame<void>(GAME_FUNCTION(shadow_cascade_debug_draw), pRecord, &holder, pFit, pCamera, pProjection); }
void DrawShadowTargetDebug(void* pTarget, agl::DrawHolder& holder, u32 cascade, const void* pMatrix, const void* pCamera, const void* pProjection) { CallGame<void>(GAME_FUNCTION(shadow_target_debug_draw), pTarget, &holder, cascade, pMatrix, pCamera, pProjection); }

}  // namespace gsys
