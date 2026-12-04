#pragma once

#include "nn/types.h"

// What the scene's passes still call in the game, by the label of the game's function (hrhost/game_scene.cpp)

namespace agl { struct DrawHolder; }

namespace gsys {

void DrawColorCopyFirst(void* pObject, agl::DrawHolder& holder, void* pView);   // color_copy_first_draw
void DrawColorCopyLayers(void* pObject, agl::DrawHolder& holder, void* pView);   // color_copy_layers_draw
void DrawColorCopyLast(void* pObject, agl::DrawHolder& holder, void* pView);   // color_copy_last_draw
void DrawColorCopyTextures(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pConfig);   // color_copy_textures_draw
void DrawColorCopyResult(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pInput);   // color_copy_result_draw
void DrawClosestSurfaces(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView);   // color_copy_middle_draw
void DrawTexturePart(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView);   // color_copy_texture_part_draw
void DrawOptionalPart(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView);   // color_copy_optional_draw
void DrawColorCopyEnd(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pSize);   // color_copy_end_draw
void DrawColorCopy(void* pObject, agl::DrawHolder& holder, u32 kind, const void* pTarget, const void* pViewport);   // color_copy_draw
void DrawSecondColorCopy(void* pObject, agl::DrawHolder& holder, u32 kind, const void* pArgument, const void* pTarget, const void* pViewport);   // color_copy_second_draw
void PrepareRequests(void* pRequests, agl::DrawHolder& holder);   // prepare_requests
void DrawEndViewImages(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pPipeline, void* pInputs, void* pUnk);   // pass_end_view_images
void DrawGeneratedNoise(void* pObject, agl::DrawHolder& holder);   // noise_gen_holder_render
void DrawGradientNoise(void* pNoise, agl::DrawHolder& holder);   // noise_gradient_render
void UpdateMapFrame(void* pObject, agl::DrawHolder& holder);   // map_frame_hook
void DrawProbeObjects(void* pObject, agl::DrawHolder& holder, u32 viewSlot, u32 isProbeView);   // probe_objects_draw
void* GetBakeLightLists(void* pManager);   // bake_light_lists
void SetVolumeMaskCamera(f32 nearDistance, f32 farDistance, void* pMask, u32 viewSlot, const void* pProjection, const void* pViewMatrix);   // volume_mask_camera_set
void DrawVolumeMaskModels(void* pMask, agl::DrawHolder& holder, u32 viewSlot);   // volume_mask_models_draw
void DrawVolumeMaskTarget(void* pMask, agl::DrawHolder& holder, u32 viewSlot, void* pDepth);   // volume_mask_draw
void* GetActorModels(void* pActor);   // actor_model_list
void CalcModelListSphere(void* pList, void* pSphere);   // model_list_point_calc
void CopyTextureLevels(void* pFrom, agl::DrawHolder& holder, void* pTo);   // texture_copy_levels
void RepeatSnapshotRequest(void* pRequest);   // snapshot_request_repeat
void MoveSnapshotRequest(void* pList, void* pNode);   // snapshot_request_move
bool HasVfxMethod(const void* pView, u32 method);   // vfx_view_has_method
void FilterCubeMap(void* pEntry, agl::DrawHolder& holder);   // pass_cubemap_filter_caller
void ReleaseEnvCubeEntry(void* pEntry, u32 keeps);   // env_cube_entry_release
void RestartLightActor(void* pActor);   // light_actor_restart
bool UpdateResourceHandle(void* pHandle, u64 unk);   // resource_handle_update
bool IsResourceFailed(const void* pHandle);   // resource_handle_is_failed
void ReleaseResourceHandle(void* pHandle);   // resource_handle_release
void RemakeLocalShadowMemory(void* pManager, void* pMap, void* pMemory, u32 size);   // local_shadow_memory_remake
void WriteLocalShadowHandle(void* pMap);   // local_shadow_handle_write

}  // namespace gsys
