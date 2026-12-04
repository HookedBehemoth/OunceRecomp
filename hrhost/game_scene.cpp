// The game's functions that the scene's passes in libs still call (gsys_GameScene.h)
#include "agl/agl_DrawHolder.h"
#include "game_call.h"
#include "gsys/gsys_GameScene.h"

using hrhost::CallGame;

namespace gsys {

void DrawColorCopyFirst(void* pObject, agl::DrawHolder& holder, void* pView) { CallGame<void>(GAME_FUNCTION(color_copy_first_draw), pObject, &holder, pView); }
void DrawColorCopyLayers(void* pObject, agl::DrawHolder& holder, void* pView) { CallGame<void>(GAME_FUNCTION(color_copy_layers_draw), pObject, &holder, pView); }
void DrawColorCopyLast(void* pObject, agl::DrawHolder& holder, void* pView) { CallGame<void>(GAME_FUNCTION(color_copy_last_draw), pObject, &holder, pView); }
void DrawColorCopyTextures(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pConfig) { CallGame<void>(GAME_FUNCTION(color_copy_textures_draw), pObject, &holder, viewSlot, pConfig); }
void DrawColorCopyResult(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pInput) { CallGame<void>(GAME_FUNCTION(color_copy_result_draw), pObject, &holder, viewSlot, pInput); }
void DrawClosestSurfaces(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView) { CallGame<void>(GAME_FUNCTION(color_copy_middle_draw), pObject, &holder, viewSlot, pView); }
void DrawTexturePart(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView) { CallGame<void>(GAME_FUNCTION(color_copy_texture_part_draw), pObject, &holder, viewSlot, pView); }
void DrawOptionalPart(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView) { CallGame<void>(GAME_FUNCTION(color_copy_optional_draw), pObject, &holder, viewSlot, pView); }
void DrawColorCopyEnd(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pSize) { CallGame<void>(GAME_FUNCTION(color_copy_end_draw), pObject, &holder, viewSlot, pSize); }
void DrawColorCopy(void* pObject, agl::DrawHolder& holder, u32 kind, const void* pTarget, const void* pViewport) { CallGame<void>(GAME_FUNCTION(color_copy_draw), pObject, &holder, kind, pTarget, pViewport); }
void DrawSecondColorCopy(void* pObject, agl::DrawHolder& holder, u32 kind, const void* pArgument, const void* pTarget, const void* pViewport) { CallGame<void>(GAME_FUNCTION(color_copy_second_draw), pObject, &holder, kind, pArgument, pTarget, pViewport); }
void PrepareRequests(void* pRequests, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(prepare_requests), pRequests, &holder); }
void DrawEndViewImages(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pPipeline, void* pInputs, void* pUnk) { CallGame<void>(GAME_FUNCTION(pass_end_view_images), pObject, &holder, viewSlot, pPipeline, pInputs, pUnk); }
void DrawGeneratedNoise(void* pObject, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(noise_gen_holder_render), pObject, &holder); }
void DrawGradientNoise(void* pNoise, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(noise_gradient_render), pNoise, &holder); }
void UpdateMapFrame(void* pObject, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(map_frame_hook), pObject, &holder); }
void DrawProbeObjects(void* pObject, agl::DrawHolder& holder, u32 viewSlot, u32 isProbeView) { CallGame<void>(GAME_FUNCTION(probe_objects_draw), pObject, &holder, viewSlot, isProbeView); }
void* GetBakeLightLists(void* pManager) { return CallGame<void*>(GAME_FUNCTION(bake_light_lists), pManager); }
void SetVolumeMaskCamera(f32 nearDistance, f32 farDistance, void* pMask, u32 viewSlot, const void* pProjection, const void* pViewMatrix) { CallGame<void>(GAME_FUNCTION(volume_mask_camera_set), nearDistance, farDistance, pMask, viewSlot, pProjection, pViewMatrix); }
void DrawVolumeMaskModels(void* pMask, agl::DrawHolder& holder, u32 viewSlot) { CallGame<void>(GAME_FUNCTION(volume_mask_models_draw), pMask, &holder, viewSlot); }
void DrawVolumeMaskTarget(void* pMask, agl::DrawHolder& holder, u32 viewSlot, void* pDepth) { CallGame<void>(GAME_FUNCTION(volume_mask_draw), pMask, &holder, viewSlot, pDepth); }
void* GetActorModels(void* pActor) { return CallGame<void*>(GAME_FUNCTION(actor_model_list), pActor); }
void CalcModelListSphere(void* pList, void* pSphere) { CallGame<void>(GAME_FUNCTION(model_list_point_calc), pList, pSphere); }
void CopyTextureLevels(void* pFrom, agl::DrawHolder& holder, void* pTo) { CallGame<void>(GAME_FUNCTION(texture_copy_levels), pFrom, &holder, pTo); }
void RepeatSnapshotRequest(void* pRequest) { CallGame<void>(GAME_FUNCTION(snapshot_request_repeat), pRequest); }
void MoveSnapshotRequest(void* pList, void* pNode) { CallGame<void>(GAME_FUNCTION(snapshot_request_move), pList, pNode); }
bool HasVfxMethod(const void* pView, u32 method) { return (CallGame<u32>(GAME_FUNCTION(vfx_view_has_method), pView, method) & 1) != 0; }
void FilterCubeMap(void* pEntry, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(pass_cubemap_filter_caller), pEntry, &holder); }
void ReleaseEnvCubeEntry(void* pEntry, u32 keeps) { CallGame<void>(GAME_FUNCTION(env_cube_entry_release), pEntry, keeps); }
void RestartLightActor(void* pActor) { CallGame<void>(GAME_FUNCTION(light_actor_restart), pActor); }
bool UpdateResourceHandle(void* pHandle, u64 unk) { return (CallGame<u32>(GAME_FUNCTION(resource_handle_update), pHandle, unk) & 1) != 0; }
bool IsResourceFailed(const void* pHandle) { return (CallGame<u32>(GAME_FUNCTION(resource_handle_is_failed), pHandle) & 1) != 0; }
void ReleaseResourceHandle(void* pHandle) { CallGame<void>(GAME_FUNCTION(resource_handle_release), pHandle); }
void RemakeLocalShadowMemory(void* pManager, void* pMap, void* pMemory, u32 size) { CallGame<void>(GAME_FUNCTION(local_shadow_memory_remake), pManager, pMap, pMemory, size); }
void WriteLocalShadowHandle(void* pMap) { CallGame<void>(GAME_FUNCTION(local_shadow_handle_write), pMap); }

}  // namespace gsys
