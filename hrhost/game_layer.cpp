// The game's functions of agl_GameLayer.h
#include "agl/agl_DrawHolder.h"
#include "game_call.h"
#include "agl/agl_GameLayer.h"

using hrhost::CallGame;

namespace agl {

void SubmitLayerList(void* pList, u32 kind, u32 isLast, u32 unk) { CallGame<void>(GAME_FUNCTION(layer_list_submit), pList, kind, isLast, unk); }
void WaitForHolder(void* pHolder) { CallGame<void>(GAME_FUNCTION(draw_holder_wait), pHolder); }
void FinishHolder(void* pHolder) { CallGame<void>(GAME_FUNCTION(draw_holder_finish), pHolder); }
void RestartLayerDisplay(void* pDisplay) { CallGame<void>(GAME_FUNCTION(layer_display_restart), pDisplay); }
void DrawLayerDisplay(void* pDisplay, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(layer_display_draw), pDisplay, &holder); }
void EndLayerDisplayLists(void* pDisplay) { CallGame<void>(GAME_FUNCTION(layer_display_lists_end), pDisplay); }
void DrawLayerDebug(void* pLayer, void* pStep) { CallGame<void>(GAME_FUNCTION(layer_debug_draw), pLayer, pStep); }
void DrawLayerDither(void* pObject, agl::DrawHolder& holder, u32 unk, void* pBuffer, void* pViewport) { CallGame<void>(GAME_FUNCTION(layer_dither_draw), pObject, &holder, unk, pBuffer, pViewport); }
void DrawLayerCapture(void* pObject, agl::DrawHolder& holder, void* pBuffer, void* pViewport) { CallGame<void>(GAME_FUNCTION(layer_capture_draw), pObject, &holder, pBuffer, pViewport); }
void BeginLayerCapture(void* pObject, agl::DrawHolder& holder, const void* pTexture) { CallGame<void>(GAME_FUNCTION(layer_capture_begin), pObject, &holder, pTexture); }
void BeginOutputObject(void* pObject, agl::DrawHolder& holder) { CallGame<void>(GAME_FUNCTION(output_object_begin), pObject, &holder); }
void DrawOutputObject(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pBuffer) { CallGame<void>(GAME_FUNCTION(output_object_draw), pObject, &holder, viewSlot, pBuffer); }
void DrawBlitOverlay(void* pOverlay, agl::DrawHolder& holder, void* pWindow) { CallGame<void>(GAME_FUNCTION(blit_overlay), pOverlay, &holder, pWindow); }
void SelectProgramShaders(void* pProgram) { CallGame<void>(GAME_FUNCTION(program_shaders_select), pProgram); }
void ReleaseGpuMemory(void* pAddress) { CallGame<void>(GAME_FUNCTION(gpu_memory_release), pAddress); }
void CreateTexturePoolRecord(void* pRecord, u32 unk, u32 index, u32 arenas, u32 textures, u64 size, u32 flags, void* pHeap) { CallGame<void>(GAME_FUNCTION(dta_pool_record_create), pRecord, unk, index, arenas, textures, size, flags, pHeap); }
void CheckTextureLeaks(void* pAllocator) { CallGame<void>(GAME_FUNCTION(dta_check_leaks), pAllocator); }
void BeginProfiler(void* pProfiler, void* pName, u32 color) { CallGame<void>(GAME_FUNCTION(profiler_begin), pProfiler, pName, color); }
void AllocateReducedShadow(void* pReduced, agl::DrawHolder& holder, void* pTexture, u32 unk) { CallGame<void>(GAME_FUNCTION(shadow_reduced_allocate), pReduced, &holder, pTexture, unk); }
void ReleaseReducedShadow(void* pReduced) { CallGame<void>(GAME_FUNCTION(shadow_reduced_release), pReduced); }

}  // namespace agl
