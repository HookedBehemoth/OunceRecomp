#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// What the layers, the recording and the textures still call in the game, by the label of the game's function
// (the bodies are the boundary's, engine/engine_Boundary.h)

namespace agl { struct DrawHolder; }

namespace agl {

GUEST_CALL(draw_holder_wait) void WaitForHolder(void* pHolder);
GUEST_CALL(draw_holder_finish) void FinishHolder(void* pHolder);
GUEST_CALL(layer_display_restart) void RestartLayerDisplay(void* pDisplay);
GUEST_CALL(layer_display_draw) void DrawLayerDisplay(void* pDisplay, agl::DrawHolder& holder);
GUEST_CALL(layer_display_lists_end) void EndLayerDisplayLists(void* pDisplay);
GUEST_CALL(layer_debug_draw) void DrawLayerDebug(void* pLayer, void* pStep);
GUEST_CALL(layer_dither_draw) void DrawLayerDither(void* pObject, agl::DrawHolder& holder, u32 unk, void* pBuffer, void* pViewport);
GUEST_CALL(layer_capture_draw) void DrawLayerCapture(void* pObject, agl::DrawHolder& holder, void* pBuffer, void* pViewport);
GUEST_CALL(layer_capture_begin) void BeginLayerCapture(void* pObject, agl::DrawHolder& holder, const void* pTexture);
GUEST_CALL(output_object_draw) void DrawOutputObject(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pBuffer);
/// What the game draws over the window's blit (the engine's object; null: none)
struct BlitOverlay;
__attribute__((weak)) extern BlitOverlay* const s_pBlitOverlay;
GUEST_CALL(blit_overlay) void DrawBlitOverlay(BlitOverlay* pOverlay, agl::DrawHolder& holder, void* pWindow);
GUEST_CALL(program_shaders_select) void SelectProgramShaders(void* pProgram);
GUEST_CALL(gpu_memory_release) void ReleaseGpuMemory(void* pAddress);
GUEST_CALL(dta_pool_record_create) void CreateTexturePoolRecord(void* pRecord, u32 unk, u32 index, u32 arenas, u32 textures, u64 size, u32 flags, void* pHeap);
GUEST_CALL(dta_check_leaks) void CheckTextureLeaks(void* pAllocator);
GUEST_CALL(profiler_begin) void BeginProfiler(void* pProfiler, void* pName, u32 color);
GUEST_CALL(shadow_reduced_allocate) void AllocateReducedShadow(void* pReduced, agl::DrawHolder& holder, void* pTexture, u32 unk);
GUEST_CALL(shadow_reduced_release) void ReleaseReducedShadow(void* pReduced);

}  // namespace agl
