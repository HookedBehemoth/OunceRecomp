#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// What the scene's passes still call in the game, by the label of the game's function (the
// bodies are the boundary's, engine/engine_Boundary.h)

namespace agl { struct DrawHolder; }

namespace gsys {

GUEST_CALL(color_copy_first_draw) void DrawColorCopyFirst(void* pObject, agl::DrawHolder& holder, void* pView);
GUEST_CALL(color_copy_layers_draw) void DrawColorCopyLayers(void* pObject, agl::DrawHolder& holder, void* pView);
GUEST_CALL(color_copy_last_draw) void DrawColorCopyLast(void* pObject, agl::DrawHolder& holder, void* pView);
GUEST_CALL(color_copy_textures_draw) void DrawColorCopyTextures(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pConfig);
GUEST_CALL(color_copy_result_draw) void DrawColorCopyResult(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pInput);
GUEST_CALL(color_copy_middle_draw) void DrawClosestSurfaces(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView);
GUEST_CALL(color_copy_texture_part_draw) void DrawTexturePart(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView);
GUEST_CALL(color_copy_optional_draw) void DrawOptionalPart(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pView);
GUEST_CALL(color_copy_end_draw) void DrawColorCopyEnd(void* pObject, agl::DrawHolder& holder, u32 viewSlot, const void* pSize);
GUEST_CALL(color_copy_draw) void DrawColorCopy(void* pObject, agl::DrawHolder& holder, u32 kind, const void* pTarget, const void* pViewport);
GUEST_CALL(color_copy_second_draw) void DrawSecondColorCopy(void* pObject, agl::DrawHolder& holder, u32 kind, const void* pArgument, const void* pTarget, const void* pViewport);
GUEST_CALL(prepare_requests) void PrepareRequests(void* pRequests, agl::DrawHolder& holder);
GUEST_CALL(pass_end_view_images) void DrawEndViewImages(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pPipeline, void* pInputs, void* pUnk);
GUEST_CALL(probe_objects_draw) void DrawProbeObjects(void* pObject, agl::DrawHolder& holder, u32 viewSlot, u32 isProbeView);
GUEST_CALL(bake_light_lists) void* GetBakeLightLists(void* pManager);
GUEST_CALL(volume_mask_camera_set) void SetVolumeMaskCamera(f32 nearDistance, f32 farDistance, void* pMask, u32 viewSlot, const void* pProjection, const void* pViewMatrix);
GUEST_CALL(volume_mask_models_draw) void DrawVolumeMaskModels(void* pMask, agl::DrawHolder& holder, u32 viewSlot);
GUEST_CALL(volume_mask_draw) void DrawVolumeMaskTarget(void* pMask, agl::DrawHolder& holder, u32 viewSlot, void* pDepth);
GUEST_CALL(actor_model_list) void* GetActorModels(void* pActor);
GUEST_CALL(model_list_point_calc) void CalcModelListSphere(void* pList, void* pSphere);
GUEST_CALL(snapshot_request_repeat) void RepeatSnapshotRequest(void* pRequest);
GUEST_CALL(snapshot_request_move) void MoveSnapshotRequest(void* pList, void* pNode);
GUEST_CALL(vfx_view_has_method) bool HasVfxMethod(const void* pView, u32 method);
GUEST_CALL(pass_cubemap_filter_caller) void FilterCubeMap(void* pEntry, agl::DrawHolder& holder);
GUEST_CALL(env_cube_entry_release) void ReleaseEnvCubeEntry(void* pEntry, u32 keeps);
GUEST_CALL(light_actor_restart) void RestartLightActor(void* pActor);
GUEST_CALL(vfx_light_pools_report) void ReportVfxLightPools(void* pManager);
GUEST_CALL(fluid_area_calc) void CalcFluidArea(void* pRenderer);         // a volume renderer's area, registered, interpolated
GUEST_CALL(fluid_area_unregister) void UnregisterFluidArea(void* pRenderer);   // and given back   // f_831e9600: when an effect's light could not be made: counts the pools'
GUEST_CALL(local_shadow_memory_remake) void RemakeLocalShadowMemory(void* pManager, void* pMap, void* pMemory, u32 size);
GUEST_CALL(local_shadow_handle_write) void WriteLocalShadowHandle(void* pMap);

}  // namespace gsys
