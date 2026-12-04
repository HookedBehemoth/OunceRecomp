#pragma once

#include "nn/types.h"

// What the layers, the recording and the textures still call in the game, by the label of the game's function (hrhost/game_layer.cpp)

namespace agl { struct DrawHolder; }

namespace agl {

void SubmitLayerList(void* pList, u32 kind, u32 isLast, u32 unk);   // layer_list_submit
void WaitForHolder(void* pHolder);   // draw_holder_wait
void FinishHolder(void* pHolder);   // draw_holder_finish
void RestartLayerDisplay(void* pDisplay);   // layer_display_restart
void DrawLayerDisplay(void* pDisplay, agl::DrawHolder& holder);   // layer_display_draw
void EndLayerDisplayLists(void* pDisplay);   // layer_display_lists_end
void DrawLayerDebug(void* pLayer, void* pStep);   // layer_debug_draw
void DrawLayerDither(void* pObject, agl::DrawHolder& holder, u32 unk, void* pBuffer, void* pViewport);   // layer_dither_draw
void DrawLayerCapture(void* pObject, agl::DrawHolder& holder, void* pBuffer, void* pViewport);   // layer_capture_draw
void BeginLayerCapture(void* pObject, agl::DrawHolder& holder, const void* pTexture);   // layer_capture_begin
void BeginOutputObject(void* pObject, agl::DrawHolder& holder);   // output_object_begin
void DrawOutputObject(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pBuffer);   // output_object_draw
void DrawBlitOverlay(void* pOverlay, agl::DrawHolder& holder, void* pWindow);   // blit_overlay
void SelectProgramShaders(void* pProgram);   // program_shaders_select
void ReleaseGpuMemory(void* pAddress);   // gpu_memory_release
void CreateTexturePoolRecord(void* pRecord, u32 unk, u32 index, u32 arenas, u32 textures, u64 size, u32 flags, void* pHeap);   // dta_pool_record_create
void CheckTextureLeaks(void* pAllocator);   // dta_check_leaks
void BeginProfiler(void* pProfiler, void* pName, u32 color);   // profiler_begin
void AllocateReducedShadow(void* pReduced, agl::DrawHolder& holder, void* pTexture, u32 unk);   // shadow_reduced_allocate
void ReleaseReducedShadow(void* pReduced);   // shadow_reduced_release

}  // namespace agl
